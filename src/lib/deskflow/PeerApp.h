/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/App.h"
#include "peer/PeerFileTransfer.h"
#include "peer/PeerOptions.h"
#include "peer/PeerProtocol.h"

#include <QJsonObject>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace deskflow::peer {
class PeerCoordinator;
class PeerInput;
class PeerTransport;
}
class EventQueueTimer;

//! One primary platform computer, with mutually exclusive sending/receiving.
class PeerApp : public App
{
  Q_OBJECT
public:
  PeerApp(IEventQueue *events, QString processName, deskflow::peer::PeerOptions options);
  ~PeerApp() override;
  void enqueueControl(const QJsonObject &request);

Q_SIGNALS:
  void panelUpdate(const QJsonObject &update);

protected:
  const char *daemonName() const override;
  void parseArgs() override;
  void loadConfig() override;
  bool loadConfig(const QString &) override;
  int mainLoop() override;
  void startNode() override;
  int runInner(StartupFunc) override;
  deskflow::Computer *createComputer() override;
  int start() override;

private:
  void bindInputEvents();
  void startSession();
  void cleanup();
  void inject(const deskflow::peer::Message &message);
  void sendClipboard();
  void sendFileChunks();
  void queueFileTransfer(const std::vector<std::string> &paths, const std::string &signature);
  void cancelOutgoingFileTransfer(uint8_t reason);
  void startPendingFileTransfer();
  void receiveClipboard(const deskflow::peer::Message &message);
  void receiveFileTransfer(const deskflow::peer::Message &message);
  void applyControl(const QJsonObject &request);
  void publishPanelState(int requestId = 0);
  void resetFileTransfers();
  void recordClipboardActivity(const QString &type, const QString &direction, bool failed = false);

  deskflow::peer::PeerOptions m_options;
  std::unique_ptr<deskflow::Computer> m_computer;
  std::unique_ptr<deskflow::peer::PeerInput> m_input;
  std::unique_ptr<deskflow::peer::PeerCoordinator> m_coordinator;
  std::unique_ptr<deskflow::peer::PeerTransport> m_transport;
  std::unique_ptr<deskflow::peer::PeerFileSender> m_fileSender;
  std::unique_ptr<deskflow::peer::PeerFileReceiver> m_fileReceiver;
  std::future<deskflow::peer::PeerFileSender> m_fileSenderFuture;
  EventQueueTimer *m_timer = nullptr;
  uint32_t m_hotKey = 0;
  int32_t m_x = 0;
  int32_t m_y = 0;
  int32_t m_width = 0;
  int32_t m_height = 0;
  bool m_clipboardEnabled = false;
  bool m_fileTransferEnabled = false;
  bool m_clipboardDirty = false;
  bool m_suspended = false;
  uint32_t m_clipboardSequence = 0;
  uint32_t m_nextTransferId = 0;
  uint32_t m_outgoingTransferId = 0;
  std::string m_outgoingFileContentSignature;
  uint32_t m_incomingTransferId = 0;
  uint64_t m_fileTransferEpoch = 0;
  uint64_t m_preparingFileEpoch = 0;
  std::string m_lastClipboardData;
  std::string m_latestFileListData;
  std::string m_preparingFileListData;
  std::string m_lastSuccessfulFileContentSignature;
  std::string m_pendingFileListData;
  std::vector<std::string> m_pendingFilePaths;
  bool m_localClipboardEnabled = true;
  bool m_localFileEnabled = true;
  bool m_keyboardEnabled = true;
  QString m_remoteName;
  QString m_remoteSize;
  QJsonObject m_lastPanelState;
  qint64 m_connectedAt = 0;
};
