/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/PeerApp.h"

#include "base/Event.h"
#include "base/DirectionTypes.h"
#include "base/Log.h"
#include "deskflow/AppUtil.h"
#include "common/Settings.h"
#include "deskflow/Clipboard.h"
#include "deskflow/ClipboardFileList.h"
#include "deskflow/Computer.h"
#include "deskflow/IKeyState.h"
#include "deskflow/IPlatformComputer.h"
#include "deskflow/IPrimaryComputer.h"
#include "peer/PeerCoordinator.h"
#include "peer/PeerIdentity.h"
#include "peer/PeerInput.h"
#include "peer/PeerTransport.h"

#if defined(Q_OS_WIN)
#include "platform/MSWindowsComputer.h"
#elif WINAPI_XWINDOWS
#include "platform/XWindowsComputer.h"
#endif

#include <QDateTime>
#include <QDir>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>

#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <utility>

using namespace deskflow;
using namespace deskflow::peer;

namespace {
struct PanelRequest : EventData
{
  explicit PanelRequest(QJsonObject request) : data(std::move(request)) {}
  QJsonObject data;
};

constexpr auto kReleaseModifiers = KeyModifierControl | KeyModifierAlt | KeyModifierShift;
constexpr std::array kInputEvents = {
    EventTypes::PrimaryComputerMotionOnPrimary, EventTypes::PrimaryComputerMotionOnSecondary,
    EventTypes::PrimaryComputerButtonDown, EventTypes::PrimaryComputerButtonUp, EventTypes::PrimaryComputerWheel,
    EventTypes::KeyStateKeyDown, EventTypes::KeyStateKeyUp, EventTypes::KeyStateKeyRepeat,
    EventTypes::PrimaryComputerHotkeyDown, EventTypes::PeerLocalInput, EventTypes::PeerInputReset,
    EventTypes::ComputerError, EventTypes::ComputerSuspend, EventTypes::ComputerResume,
    EventTypes::ComputerShapeChanged, EventTypes::ClipboardGrabbed, EventTypes::ClipboardChanged
};

PeerCoordinator::Edge edgeFromString(const QString &edge)
{
  if (edge == "left") return PeerCoordinator::Edge::Left;
  if (edge == "top") return PeerCoordinator::Edge::Top;
  if (edge == "bottom") return PeerCoordinator::Edge::Bottom;
  return PeerCoordinator::Edge::Right;
}

uint32_t edgeMask(const QString &edge)
{
  if (edge == "left") return static_cast<uint32_t>(DirectionMask::LeftMask);
  if (edge == "right") return static_cast<uint32_t>(DirectionMask::RightMask);
  if (edge == "top") return static_cast<uint32_t>(DirectionMask::TopMask);
  return static_cast<uint32_t>(DirectionMask::BottomMask);
}

std::string fileContentSignature(const std::vector<PeerProtocol::FileInfo> &files)
{
  std::string signature;
  for (const auto &file : files) {
    signature += file.name;
    signature.push_back('\0');
    for (int shift = 56; shift >= 0; shift -= 8)
      signature.push_back(static_cast<char>((file.size >> shift) & 0xff));
    signature.append(reinterpret_cast<const char *>(file.sha256.data()), file.sha256.size());
  }
  return signature;
}

bool isFileTransferMessage(MessageType type)
{
  return type == MessageType::FileTransferOffer || type == MessageType::FileTransferChunk ||
         type == MessageType::FileTransferFinish || type == MessageType::FileTransferAbort ||
         type == MessageType::FileTransferAck;
}
}

PeerApp::PeerApp(IEventQueue *events, QString processName, PeerOptions options)
    : App(events, processName), m_options(std::move(options))
{
}

PeerApp::~PeerApp()
{
  cleanup();
}

const char *PeerApp::daemonName() const
{
  return "deskflow-peer";
}

void PeerApp::parseArgs()
{
  // CoreArgParser selected the isolated profile before Settings was initialized.
}

void PeerApp::loadConfig()
{
  if (!m_options.managed)
    return;
  QSettings settings(QDir(m_options.stateDirectory).filePath("peer-ui.ini"), QSettings::IniFormat);
  m_keyboardEnabled = settings.value("keyboardEnabled", true).toBool();
  m_localClipboardEnabled = settings.value("clipboardEnabled", true).toBool();
  m_localFileEnabled = settings.value("fileEnabled", true).toBool();
}

bool PeerApp::loadConfig(const QString &)
{
  return false;
}

Computer *PeerApp::createComputer()
{
#if defined(Q_OS_WIN)
  return new Computer(new MSWindowsComputer(true, true, getEvents(), true), getEvents());
#elif WINAPI_XWINDOWS
  return new Computer(new XWindowsComputer(qgetenv("DISPLAY").constData(), true, getEvents()), getEvents());
#else
  throw std::runtime_error("peer mode currently requires Linux X11 or Windows");
#endif
}

void PeerApp::startNode()
{
  m_computer.reset(createComputer());
  m_input = std::make_unique<PeerInput>(*m_computer);
  m_computer->getShape(m_x, m_y, m_width, m_height);
  bindInputEvents();
  m_computer->reconfigure(m_keyboardEnabled ? edgeMask(m_options.edge) : 0);
  startSession();
  m_computer->enable();
  m_hotKey = m_computer->registerHotKey(kKeyF12, kReleaseModifiers);
  if (m_hotKey == 0)
    LOG_WARN("could not register emergency hotkey; captured Ctrl+Alt+Shift+F12 still releases control");
  if (m_options.managed) {
    getEvents()->addHandler(EventTypes::PeerControl, this, [this](const Event &event) {
      applyControl(static_cast<const PanelRequest *>(event.getDataObject())->data);
    });
    publishPanelState();
  }
  getEvents()->addHandler(EventTypes::Timer, this, [this](const auto &) {
    m_coordinator->tick();
    if (m_clipboardDirty && m_transport->ready() && m_localClipboardEnabled)
      sendClipboard();
    if (m_transport->ready() && m_localClipboardEnabled && m_localFileEnabled)
      sendFileChunks();
    if (m_options.managed)
      publishPanelState();
  });
  m_timer = getEvents()->newTimer(0.1, this);
}

void PeerApp::startSession()
{
  m_nextTransferId = QRandomGenerator::system()->generate();
  if (m_nextTransferId == 0)
    ++m_nextTransferId;
  if (m_transport)
    m_transport->stop();
  m_coordinator = std::make_unique<PeerCoordinator>(m_options.name.toStdString(), edgeFromString(m_options.edge),
                                                   m_width, m_height);
  m_coordinator->send = [this](const auto &message) { m_transport->send(message); };
  m_coordinator->capture = [this]() {
    if (m_computer->isLockedToComputer())
      return false;
    if (m_computer->leave())
      return true;
    m_computer->enter(0);
    return false;
  };
  m_coordinator->release = [this](int x, int y) {
    m_computer->enter(0);
    m_computer->warpCursor(m_x + std::clamp(x, 3, m_width - 4), m_y + std::clamp(y, 3, m_height - 4));
  };
  m_coordinator->beginReceiving = [this](int x, int y, uint32_t modifiers) {
    if (!m_keyboardEnabled)
      return false;
    IKeyState::KeyButtonSet pressed;
    m_computer->getPlatformComputer()->pollPressedKeys(pressed);
    if (!pressed.empty() || m_computer->isLockedToComputer())
      return false;
    m_input->beginReceiving(modifiers);
    m_input->injectMouseMove(m_x + x, m_y + y);
    return true;
  };
  m_coordinator->endReceiving = [this]() { m_input->endReceiving(); };
  m_coordinator->inject = [this](const auto &message) { inject(message); };
  m_coordinator->stateChanged = [this](auto state) {
    switch (state) {
    case PeerCoordinator::State::Disconnected: LOG_INFO("peer control: disconnected, local input restored"); break;
    case PeerCoordinator::State::Local: LOG_INFO("peer control: local"); break;
    case PeerCoordinator::State::Pending: LOG_INFO("peer control: requesting remote screen"); break;
    case PeerCoordinator::State::Sending:
      if (m_localClipboardEnabled && m_lastClipboardData.empty())
        m_clipboardDirty = true;
      LOG_INFO("peer control: sending; Ctrl+Alt+Shift+F12 returns to this screen");
      break;
    case PeerCoordinator::State::Receiving: LOG_INFO("peer control: receiving; local physical input takes control back"); break;
    }
  };

  const PeerProtocol::HelloInfo hello{kProtocolVersion, m_options.name.toStdString(),
                                     static_cast<uint16_t>(m_width), static_cast<uint16_t>(m_height),
                                     kCapClipboard | kCapFileTransfer};
  m_transport = std::make_unique<PeerTransport>(getEvents(), getSocketMultiplexer(), m_options.address,
                                               m_options.listenAddress, hello);
  auto cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  if (cacheRoot.isEmpty()) {
    const auto genericCacheRoot = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (!genericCacheRoot.isEmpty())
      cacheRoot = genericCacheRoot + QStringLiteral("/DeskflowPeer");
  }
  if (cacheRoot.isEmpty())
    throw std::runtime_error("could not determine the file clipboard cache directory");
  cacheRoot += QStringLiteral("/peer-file-clipboard");
  m_fileReceiver = std::make_unique<PeerFileReceiver>(cacheRoot.toUtf8().toStdString());
  m_transport->connected = [this](const auto &peer) {
    m_clipboardEnabled = (peer.caps & kCapClipboard) != 0;
    m_fileTransferEnabled = (peer.caps & kCapFileTransfer) != 0;
    m_remoteSize = QStringLiteral("%1 × %2").arg(peer.screenW).arg(peer.screenH);
    m_connectedAt = QDateTime::currentMSecsSinceEpoch();
    m_remoteName = QString::fromStdString(peer.name);
    m_lastClipboardData.clear();
    m_lastSuccessfulFileContentSignature.clear();
    m_coordinator->connect(peer);
    LOG_INFO("authenticated peer %s connected (%ux%u)", peer.name.c_str(), peer.screenW, peer.screenH);
    LOG_INFO("clipboard sync: text/HTML/bitmap %s; file clipboard %s",
             m_clipboardEnabled ? "enabled" : "disabled", m_fileTransferEnabled ? "enabled" : "disabled");
  };
  m_transport->disconnected = [this]() {
    m_clipboardEnabled = false;
    m_fileTransferEnabled = false;
    m_clipboardDirty = false;
    resetFileTransfers();
    m_coordinator->disconnect();
    m_remoteSize.clear();
    m_remoteName.clear();
    m_connectedAt = 0;
  };
  m_transport->received = [this](const auto &message) {
    if (isFileTransferMessage(message.type))
      receiveFileTransfer(message);
    else if (message.type == MessageType::ClipboardData || message.type == MessageType::ClipboardRequest)
      receiveClipboard(message);
    else
      m_coordinator->receive(message);
  };
  if (!m_suspended)
    m_transport->start();
}

void PeerApp::bindInputEvents()
{
  auto *target = m_computer->getEventTarget();
  getEvents()->addHandler(EventTypes::PrimaryComputerMotionOnPrimary, target, [this](const auto &event) {
    if (!m_coordinator || !m_keyboardEnabled) return;
    const auto *motion = static_cast<IPrimaryComputer::MotionInfo *>(event.getData());
    m_coordinator->localMotion(motion->m_x - m_x, motion->m_y - m_y, m_computer->pollActiveModifiers());
  });
  getEvents()->addHandler(EventTypes::PrimaryComputerMotionOnSecondary, target, [this](const auto &event) {
    if (!m_coordinator || !m_keyboardEnabled) return;
    const auto *motion = static_cast<IPrimaryComputer::MotionInfo *>(event.getData());
    m_coordinator->relativeMotion(motion->m_x, motion->m_y);
  });
  for (const auto type : {EventTypes::PrimaryComputerButtonDown, EventTypes::PrimaryComputerButtonUp}) {
    getEvents()->addHandler(type, target, [this, type](const auto &event) {
      if (!m_coordinator || !m_keyboardEnabled) return;
      const auto *button = static_cast<IPrimaryComputer::ButtonInfo *>(event.getData());
      if (button->m_button > 0 && button->m_button < NumButtonIDs)
        m_coordinator->localInput({MessageType::MouseButton,
                                  PeerProtocol::mouseButtonPayload(button->m_button, type == EventTypes::PrimaryComputerButtonDown)});
    });
  }
  getEvents()->addHandler(EventTypes::PrimaryComputerWheel, target, [this](const auto &event) {
    if (!m_coordinator || !m_keyboardEnabled) return;
    const auto *wheel = static_cast<IPrimaryComputer::WheelInfo *>(event.getData());
    m_coordinator->localInput({MessageType::MouseWheel,
                              PeerProtocol::mouseWheelPayload(std::clamp(wheel->m_xDelta, -32768, 32767),
                                                             std::clamp(wheel->m_yDelta, -32768, 32767))});
  });
  for (const auto type : {EventTypes::KeyStateKeyDown, EventTypes::KeyStateKeyUp, EventTypes::KeyStateKeyRepeat}) {
    getEvents()->addHandler(type, target, [this, type](const auto &event) {
      if (!m_coordinator) return;
      const auto *key = static_cast<IKeyState::KeyInfo *>(event.getData());
      if (key->m_key == kKeyF12 && (key->m_mask & kReleaseModifiers) == kReleaseModifiers) {
        m_coordinator->takeLocalControl();
        return;
      }
      if (!m_keyboardEnabled)
        return;
      const auto messageType = type == EventTypes::KeyStateKeyDown ? MessageType::KeyDown :
                               type == EventTypes::KeyStateKeyUp ? MessageType::KeyUp : MessageType::KeyRepeat;
      if (key->m_button != 0) {
        const auto language = messageType == MessageType::KeyUp ? std::string{} : AppUtil::instance().getCurrentLanguageCode();
        m_coordinator->localInput({messageType, PeerProtocol::keyPayload(key->m_key, key->m_mask, key->m_button,
                                                                       std::clamp(key->m_count, 1, 1000), language)});
      }
    });
  }
  getEvents()->addHandler(EventTypes::PrimaryComputerHotkeyDown, target, [this](const auto &event) {
    const auto *hotkey = static_cast<IPrimaryComputer::HotKeyInfo *>(event.getData());
    if (m_coordinator && hotkey->m_id == m_hotKey)
      m_coordinator->takeLocalControl();
  });
  for (const auto type : {EventTypes::PeerLocalInput, EventTypes::PeerInputReset}) {
    getEvents()->addHandler(type, target, [this](const auto &) {
      if (m_coordinator)
        m_coordinator->takeLocalControl();
    });
  }
  getEvents()->addHandler(EventTypes::ComputerError, target, [this](const auto &) {
    updateExitCode(s_exitFailed);
    quit();
  });
  getEvents()->addHandler(EventTypes::ComputerSuspend, target, [this](const auto &) {
    m_suspended = true;
    if (m_transport) m_transport->stop();
  });
  getEvents()->addHandler(EventTypes::ComputerResume, target, [this](const auto &) {
    if (m_suspended && m_transport) {
      m_suspended = false;
      m_transport->start();
    }
  });
  getEvents()->addHandler(EventTypes::ComputerShapeChanged, target, [this](const auto &) {
    int32_t x, y, width, height;
    m_computer->getShape(x, y, width, height);
    if (width == m_width && height == m_height && x == m_x && y == m_y)
      return;
    if (m_transport) m_transport->stop();
    m_x = x; m_y = y; m_width = width; m_height = height;
    startSession();
  });
  for (const auto type : {EventTypes::ClipboardGrabbed, EventTypes::ClipboardChanged}) {
    getEvents()->addHandler(type, target, [this](const auto &event) {
      const auto *clipboard = static_cast<IComputer::ClipboardInfo *>(event.getData());
      if (m_localClipboardEnabled && clipboard->m_id == kClipboardClipboard)
        m_clipboardDirty = true;
    });
  }
}

void PeerApp::inject(const Message &message)
{
  if (!m_keyboardEnabled)
    return;
  switch (message.type) {
  case MessageType::MouseMoveAbs: {
    const auto motion = PeerProtocol::parseMouseMoveAbs(message.payload);
    if (motion.x >= m_width || motion.y >= m_height)
      throw ProtocolError("mouse position outside receiving screen");
    m_input->injectMouseMove(m_x + motion.x, m_y + motion.y);
    break;
  }
  case MessageType::MouseButton: {
    const auto button = PeerProtocol::parseMouseButton(message.payload);
    if (button.button == 0 || button.button >= NumButtonIDs || button.pressed > 1)
      throw ProtocolError("invalid mouse button");
    m_input->injectMouseButton(button.button, button.pressed != 0);
    break;
  }
  case MessageType::MouseWheel: {
    const auto wheel = PeerProtocol::parseMouseWheel(message.payload);
    m_input->injectMouseWheel(wheel.dx, wheel.dy);
    break;
  }
  case MessageType::KeyDown:
  case MessageType::KeyUp:
  case MessageType::KeyRepeat: {
    const auto key = PeerProtocol::parseKey(message.payload);
    if (key.button >= IKeyState::s_numButtons || key.key > 0x10ffff || (key.modifiers & ~0x707fu) != 0)
      throw ProtocolError("invalid semantic key event");
    if (message.type == MessageType::KeyDown)
      m_input->injectKeyDown(key.key, key.modifiers, key.button, key.language);
    else if (message.type == MessageType::KeyUp)
      m_input->injectKeyUp(key.button, key.modifiers);
    else
      m_input->injectKeyRepeat(key.key, key.modifiers, key.count, key.button, key.language);
    break;
  }
  default:
    throw ProtocolError("unsupported input message");
  }
}

void PeerApp::sendClipboard()
{
  m_clipboardDirty = false;
  if (!m_clipboardEnabled || !m_localClipboardEnabled || !m_transport->ready())
    return;
  Clipboard clipboard;
  if (!m_computer->getClipboard(kClipboardClipboard, &clipboard))
    return;
  if (!clipboard.open(0))
    return;
  const bool hasBitmap = clipboard.has(IClipboard::Format::Bitmap);
  const bool hasFileList = clipboard.has(IClipboard::Format::FileList);
  const auto fileListData = hasFileList && m_localFileEnabled && m_fileTransferEnabled
                                ? clipboard.get(IClipboard::Format::FileList) : std::string{};
  clipboard.close();
  if (m_fileTransferEnabled) {
    if (!fileListData.empty()) {
      try {
        const auto paths = ClipboardFileList::parse(fileListData);
        if (!paths.empty()) {
          queueFileTransfer(paths, fileListData);
          return;
        }
      } catch (const std::exception &error) {
        LOG_WARN("peer file clipboard rejected: %s", error.what());
        recordClipboardActivity("file", "sent", true);
      }
    }
    m_latestFileListData.clear();
    m_pendingFileListData.clear();
    m_pendingFilePaths.clear();
    cancelOutgoingFileTransfer(2);
  }
  if (hasFileList)
    return;
  const auto maxClipboardData = kMaxPayloadSize - 9;
  const auto data = IClipboard::marshallForNetwork(&clipboard, maxClipboardData);
  if (data.empty() || data == std::string(4, '\0') || data == m_lastClipboardData)
    return;
  if (data.size() > maxClipboardData) {
    LOG_WARN("peer clipboard data exceeds the negotiated payload limit; not transferred");
    return;
  }
  m_lastClipboardData = data;
  m_transport->send({MessageType::ClipboardData,
                     PeerProtocol::clipboardDataPayload(kClipboardClipboard, ++m_clipboardSequence,
                                                         std::vector<uint8_t>(data.begin(), data.end()))});
  recordClipboardActivity(hasBitmap ? "image" : "text", "sent");
}

void PeerApp::queueFileTransfer(const std::vector<std::string> &paths, const std::string &signature)
{
  const bool selectionChanged = signature != m_latestFileListData;
  m_latestFileListData = signature;
  m_pendingFileListData = signature;
  m_pendingFilePaths = paths;
  if (selectionChanged)
    cancelOutgoingFileTransfer(2);
  startPendingFileTransfer();
}

void PeerApp::cancelOutgoingFileTransfer(uint8_t reason)
{
  if (m_outgoingTransferId != 0 && m_transport->ready()) {
    m_transport->send({MessageType::FileTransferAbort,
                       PeerProtocol::fileTransferAbortPayload(m_outgoingTransferId, reason)});
  }
  m_outgoingTransferId = 0;
  m_outgoingFileContentSignature.clear();
  m_fileSender.reset();
}

void PeerApp::startPendingFileTransfer()
{
  if (!m_fileTransferEnabled || !m_localClipboardEnabled || !m_localFileEnabled ||
      !m_transport->ready() || m_pendingFilePaths.empty() ||
      m_fileSenderFuture.valid() || m_fileSender || m_outgoingTransferId != 0) {
    return;
  }
  auto paths = std::move(m_pendingFilePaths);
  m_pendingFilePaths.clear();
  m_preparingFileListData = std::move(m_pendingFileListData);
  m_preparingFileEpoch = m_fileTransferEpoch;
  m_pendingFileListData.clear();
  m_fileSenderFuture = std::async(std::launch::async, [paths = std::move(paths)] { return PeerFileSender(paths); });
}

void PeerApp::sendFileChunks()
{
  if (!m_fileTransferEnabled || !m_localClipboardEnabled || !m_localFileEnabled ||
      !m_transport->ready())
    return;

  if (m_fileSenderFuture.valid() &&
      m_fileSenderFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    try {
      auto sender = std::make_unique<PeerFileSender>(m_fileSenderFuture.get());
      const auto contentSignature = fileContentSignature(sender->files());
      if (m_preparingFileEpoch == m_fileTransferEpoch && m_preparingFileListData == m_latestFileListData &&
          contentSignature != m_lastSuccessfulFileContentSignature) {
        m_fileSender = std::move(sender);
        m_outgoingFileContentSignature = contentSignature;
        ++m_nextTransferId;
        if (m_nextTransferId == 0)
          ++m_nextTransferId;
        m_outgoingTransferId = m_nextTransferId;
        m_transport->send({MessageType::FileTransferOffer,
                           PeerProtocol::fileTransferOfferPayload(m_outgoingTransferId, m_fileSender->files())});
      }
    } catch (const std::exception &e) {
      LOG_WARN("peer file clipboard could not be prepared: %s", e.what());
      recordClipboardActivity(QStringLiteral("file"), QStringLiteral("sent"), true);
      if (m_outgoingTransferId != 0 && m_transport->ready()) {
        m_transport->send({MessageType::FileTransferAbort,
                           PeerProtocol::fileTransferAbortPayload(m_outgoingTransferId, 3)});
      }
      m_outgoingTransferId = 0;
      m_outgoingFileContentSignature.clear();
      m_fileSender.reset();
    }
    m_preparingFileListData.clear();
  }

  if (!m_fileSender) {
    startPendingFileTransfer();
    return;
  }

  try {
    for (int count = 0; count < 8; ++count) {
      const auto chunk = m_fileSender->nextChunk();
      if (!chunk) {
        if (m_fileSender->done()) {
          m_transport->send({MessageType::FileTransferFinish,
                             PeerProtocol::fileTransferFinishPayload(m_outgoingTransferId)});
          m_fileSender.reset();
        }
        return;
      }
      m_transport->send({MessageType::FileTransferChunk,
                         PeerProtocol::fileTransferChunkPayload(m_outgoingTransferId, chunk->fileIndex,
                                                               chunk->offset, chunk->data)});
    }
  } catch (const std::exception &e) {
    LOG_WARN("peer file clipboard transfer failed: %s", e.what());
    recordClipboardActivity(QStringLiteral("file"), QStringLiteral("sent"), true);
    if (m_outgoingTransferId != 0) {
      m_transport->send({MessageType::FileTransferAbort,
                         PeerProtocol::fileTransferAbortPayload(m_outgoingTransferId, 3)});
    }
    m_outgoingTransferId = 0;
    m_outgoingFileContentSignature.clear();
    m_fileSender.reset();
  }
}

void PeerApp::receiveFileTransfer(const Message &message)
{
  if (!m_fileTransferEnabled)
    throw ProtocolError("file-transfer capability not negotiated");
  if (!m_fileReceiver)
    throw ProtocolError("file-transfer receiver is unavailable");

  if (!m_localClipboardEnabled || !m_localFileEnabled) {
    if (message.type == MessageType::FileTransferOffer) {
      const auto offer = PeerProtocol::parseFileTransferOffer(message.payload);
      m_transport->send({MessageType::FileTransferAbort, PeerProtocol::fileTransferAbortPayload(offer.transferId, 6)});
    }
    if (m_fileReceiver->active())
      m_fileReceiver->cancel();
    m_incomingTransferId = 0;
    return;
  }

  try {
    switch (message.type) {
    case MessageType::FileTransferOffer: {
      if (m_fileReceiver->active()) {
        m_fileReceiver->cancel();
        m_incomingTransferId = 0;
      }
      const auto offer = PeerProtocol::parseFileTransferOffer(message.payload);
      m_incomingTransferId = offer.transferId;
      m_fileReceiver->begin(offer);
      break;
    }
    case MessageType::FileTransferChunk: {
      const auto chunk = PeerProtocol::parseFileTransferChunk(message.payload);
      if (chunk.transferId != m_incomingTransferId)
        throw ProtocolError("file-transfer chunk does not match the active transfer");
      m_fileReceiver->writeChunk(chunk);
      break;
    }
    case MessageType::FileTransferFinish: {
      const auto finish = PeerProtocol::parseFileTransferFinish(message.payload);
      if (finish.transferId != m_incomingTransferId)
        throw ProtocolError("file-transfer finish does not match the active transfer");
      const auto paths = m_fileReceiver->finish(finish.transferId);
      Clipboard clipboard;
      const auto fileListData = ClipboardFileList::serialize(paths);
      clipboard.open(0);
      clipboard.empty();
      clipboard.add(IClipboard::Format::FileList, fileListData);
      clipboard.close();
      m_latestFileListData = fileListData;
      m_lastClipboardData = std::string(4, '\0');
      m_incomingTransferId = 0;
      if (m_computer->getPlatformComputer()->setClipboard(kClipboardClipboard, &clipboard)) {
        m_transport->send({MessageType::FileTransferAck, PeerProtocol::fileTransferAckPayload(finish.transferId)});
        recordClipboardActivity(QStringLiteral("file"), QStringLiteral("received"));
      } else {
        LOG_WARN("could not publish received file clipboard");
        recordClipboardActivity(QStringLiteral("file"), QStringLiteral("received"), true);
        m_transport->send({MessageType::FileTransferAbort,
                           PeerProtocol::fileTransferAbortPayload(finish.transferId, 5)});
      }
      break;
    }
    case MessageType::FileTransferAbort: {
      const auto abort = PeerProtocol::parseFileTransferAbort(message.payload);
      if (m_outgoingTransferId != 0 && abort.transferId == m_outgoingTransferId) {
        recordClipboardActivity("file", "sent", true);
        m_outgoingTransferId = 0;
        m_outgoingFileContentSignature.clear();
        m_fileSender.reset();
        startPendingFileTransfer();
      } else if (m_incomingTransferId != 0 && abort.transferId == m_incomingTransferId) {
        m_fileReceiver->abort(abort.transferId);
        m_incomingTransferId = 0;
      }
      break;
    }
    case MessageType::FileTransferAck: {
      const auto ack = PeerProtocol::parseFileTransferAck(message.payload);
      if (m_outgoingTransferId == ack.transferId && !m_fileSender) {
        m_lastSuccessfulFileContentSignature = m_outgoingFileContentSignature;
        recordClipboardActivity(QStringLiteral("file"), QStringLiteral("sent"));
        m_outgoingTransferId = 0;
        m_outgoingFileContentSignature.clear();
        startPendingFileTransfer();
      }
      break;
    }
    default:
      throw ProtocolError("unsupported file-transfer message");
    }
  } catch (const ProtocolError &) {
    throw;
  } catch (const std::exception &e) {
    LOG_WARN("could not receive peer file clipboard: %s", e.what());
    recordClipboardActivity(QStringLiteral("file"), QStringLiteral("received"), true);
    const auto transferId = m_incomingTransferId;
    if (m_fileReceiver->active())
      m_fileReceiver->cancel();
    m_incomingTransferId = 0;
    if (transferId != 0 && m_transport->ready()) {
      m_transport->send({MessageType::FileTransferAbort, PeerProtocol::fileTransferAbortPayload(transferId, 4)});
    }
  }
}

void PeerApp::receiveClipboard(const Message &message)
{
  if (!m_clipboardEnabled)
    throw ProtocolError("clipboard capability not negotiated");
  if (!m_localClipboardEnabled)
    return;
  if (message.type == MessageType::ClipboardRequest) {
    if (PeerProtocol::parseClipboardRequest(message.payload).id != kClipboardClipboard)
      throw ProtocolError("unsupported clipboard selection");
    m_lastClipboardData.clear();
    m_clipboardDirty = true;
    return;
  }
  const auto info = PeerProtocol::parseClipboardData(message.payload);
  if (info.id != kClipboardClipboard)
    throw ProtocolError("unsupported clipboard selection");
  const std::string data(info.data.begin(), info.data.end());
  if (data == m_lastClipboardData)
    return;
  Clipboard clipboard;
  IClipboard::unmarshallNetwork(&clipboard, data, 0);
  m_lastClipboardData = data;
  m_clipboardDirty = false;
  const bool published = m_computer->getPlatformComputer()->setClipboard(kClipboardClipboard, &clipboard);
  if (m_options.managed && clipboard.open(0)) {
    const bool hasBitmap = clipboard.has(IClipboard::Format::Bitmap);
    clipboard.close();
    recordClipboardActivity(hasBitmap ? "image" : "text", "received", !published);
  }
}

void PeerApp::resetFileTransfers()
{
  ++m_fileTransferEpoch;
  m_preparingFileListData.clear();
  m_latestFileListData.clear();
  m_pendingFileListData.clear();
  m_pendingFilePaths.clear();
  m_lastSuccessfulFileContentSignature.clear();
  cancelOutgoingFileTransfer(6);
  if (m_incomingTransferId && m_transport->ready()) {
    m_transport->send({MessageType::FileTransferAbort,
                       PeerProtocol::fileTransferAbortPayload(m_incomingTransferId, 6)});
  }
  if (m_fileReceiver)
    m_fileReceiver->cancel();
  m_incomingTransferId = 0;
}

void PeerApp::enqueueControl(const QJsonObject &request)
{
  getEvents()->addEvent(Event(EventTypes::PeerControl, this, new PanelRequest(request)));
}

void PeerApp::applyControl(const QJsonObject &request)
{
  const auto command = request.value("command").toString();
  if (command == "reclaim") {
    m_coordinator->takeLocalControl();
  } else if (command == "settings") {
    const auto edge = request.value("edge").toString(m_options.edge);
    const bool keyboard = request.value("keyboardEnabled").toBool(m_keyboardEnabled);
    if (edge != m_options.edge || keyboard != m_keyboardEnabled) {
      if (!keyboard)
        m_coordinator->takeLocalControl();
      m_options.edge = edge;
      m_coordinator->setEdge(edgeFromString(edge));
      m_keyboardEnabled = keyboard;
      m_computer->reconfigure(keyboard ? edgeMask(edge) : 0);
    }
    const bool clipboard = request.value("clipboardEnabled").toBool(m_localClipboardEnabled);
    const bool files = request.value("fileEnabled").toBool(m_localFileEnabled);
    if (clipboard != m_localClipboardEnabled) {
      m_clipboardDirty = false;
      m_lastClipboardData.clear();
    }
    if ((m_localClipboardEnabled && !clipboard) || (m_localFileEnabled && !files))
      resetFileTransfers();
    m_localClipboardEnabled = clipboard;
    m_localFileEnabled = files;
  }
  publishPanelState(request.value("id").toInt());
}

void PeerApp::publishPanelState(int requestId)
{
  auto status = QStringLiteral("connecting");
  QString issue;
  switch (m_coordinator->state()) {
  case PeerCoordinator::State::Sending: status = "sending"; break;
  case PeerCoordinator::State::Receiving: status = "receiving"; break;
  case PeerCoordinator::State::Disconnected:
    if (m_transport->pairingIssue() == PeerTransport::PairingIssue::Fingerprint)
      issue = "fingerprint";
    else if (m_transport->pairingIssue() == PeerTransport::PairingIssue::DuplicateName)
      issue = "name";
    if (!issue.isEmpty())
      status = "rejected";
    break;
  default: status = "connected"; break;
  }
  QJsonObject state{
      {"issue", issue},
      {"status", status}, {"edge", m_options.edge}, {"remoteName", m_remoteName}, {"remoteSize", m_remoteSize},
      {"localSize", QStringLiteral("%1 × %2").arg(m_width).arg(m_height)}, {"connectedAt", m_connectedAt},
      {"latencyMs", m_transport->latencyMs()}, {"keyboardEnabled", m_keyboardEnabled},
      {"clipboardEnabled", m_localClipboardEnabled}, {"fileEnabled", m_localFileEnabled},
      {"supportsClipboard", m_clipboardEnabled}, {"supportsFiles", m_fileTransferEnabled},
      {"transfer", m_incomingTransferId ? "received" : m_outgoingTransferId ? "sent" : ""}
  };
  if (!requestId && state == m_lastPanelState)
    return;
  m_lastPanelState = state;
  if (requestId)
    state.insert("id", requestId);
  Q_EMIT panelUpdate(state);
}

void PeerApp::recordClipboardActivity(const QString &type, const QString &direction, bool failed)
{
  if (!m_options.managed)
    return;
  const QJsonObject activity{{"type", type}, {"direction", direction}, {"failed", failed},
                             {"time", QDateTime::currentMSecsSinceEpoch()}};
  Q_EMIT panelUpdate(QJsonObject{{"activity", activity}});
}

void PeerApp::cleanup()
{
  if (m_transport) {
    m_transport->stop();
    m_transport.reset();
  }
  if (m_coordinator) {
    m_coordinator->disconnect();
    m_coordinator.reset();
  }
  if (m_timer) {
    getEvents()->deleteTimer(m_timer);
    m_timer = nullptr;
  }
  getEvents()->removeHandler(EventTypes::Timer, this);
  if (m_computer) {
    if (m_hotKey != 0) {
      m_computer->unregisterHotKey(m_hotKey);
      m_hotKey = 0;
    }
    for (const auto type : kInputEvents)
      getEvents()->removeHandler(type, m_computer->getEventTarget());
    if (m_input) m_input->endReceiving();
    m_input.reset();
    m_computer->disable();
    m_computer.reset();
  }
  getEvents()->removeHandler(EventTypes::PeerControl, this);
  setSocketMultiplexer(nullptr);
}

int PeerApp::mainLoop()
{
  const auto fingerprint = prepareIdentity(m_options.trustedFingerprint);
  QTextStream(stdout) << "Peer identity: " << m_options.name << '\n'
                      << "SHA256: " << fingerprint << '\n'
                      << "Profile: " << m_options.stateDirectory << Qt::endl;
  if (m_options.initializeOnly)
    return s_exitSuccess;

  setSocketMultiplexer(std::make_unique<SocketMultiplexer>());
  try {
    startNode();
    const int result = getEvents()->loop();
    cleanup();
    return result;
  } catch (...) {
    cleanup();
    throw;
  }
}

int PeerApp::runInner(StartupFunc startup)
{
  return startup ? startup() : s_exitFailed;
}

int PeerApp::start()
{
  initApp();
  return mainLoop();
}
