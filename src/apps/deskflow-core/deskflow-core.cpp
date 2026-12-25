/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016, 2025 - 2026 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2002 Chris Schoeneman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "CoreArgParser.h"

#include "arch/Arch.h"
#include "base/EventQueue.h"
#include "base/Log.h"
#include "common/Constants.h"
#include "common/ExitCodes.h"
#include "common/Settings.h"
#include "deskflow/ClientApp.h"
#include "deskflow/PeerApp.h"
#include "deskflow/ServerApp.h"
#include "deskflow/ipc/CoreIpcServer.h"
#include "peer/PeerIdentity.h"

#if defined(Q_OS_WIN)
#include "arch/win32/ArchMiscWindows.h"
#endif

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QSharedMemory>
#include <QTextStream>
#include <QThread>

#include <exception>

void qtMessageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
  const auto utf8 = message.toUtf8();
  switch (type) {
  case QtDebugMsg:
    CLOG->print(context.file, context.line, CLOG_TAG_DEBUG "%s", utf8.constData());
    break;
  case QtInfoMsg:
    CLOG->print(context.file, context.line, CLOG_TAG_INFO "%s", utf8.constData());
    break;
  case QtWarningMsg:
    CLOG->print(context.file, context.line, CLOG_TAG_WARN "%s", utf8.constData());
    break;
  case QtCriticalMsg:
    CLOG->print(context.file, context.line, CLOG_TAG_ERR "%s", utf8.constData());
    break;
  case QtFatalMsg:
    CLOG->print(context.file, context.line, CLOG_TAG_CRIT "%s", utf8.constData());
    break;
  }
  if (type == QtFatalMsg) {
    abort();
  }
}

void showHelp(const CoreArgParser &parser)
{
  QTextStream(stdout) << parser.helpText();
}

App *createApp(const CoreArgParser &parser, EventQueue &events, const QString &processName)
{
  if (parser.serverMode()) {
    return new ServerApp(&events, processName);
  } else if (parser.clientMode()) {
    return new ClientApp(&events, processName);
  } else if (parser.peerMode()) {
    return new PeerApp(&events, processName, parser.peerOptions());
  }
  return nullptr;
}

static bool connectPanel(QLocalSocket &panel, PeerApp *peer)
{
  const auto pipe = qEnvironmentVariable("DESKFLOW_PANEL_PIPE");
  const auto key = qgetenv("DESKFLOW_PANEL_KEY");
  qunsetenv("DESKFLOW_PANEL_PIPE");
  qunsetenv("DESKFLOW_PANEL_KEY");
  if (pipe.isEmpty() || key.size() != 64)
    return false;

  panel.connectToServer(pipe);
  if (!panel.waitForConnected(3000))
    return false;
  panel.write(key + '\n');
  panel.setReadBufferSize(8192);
  QObject::connect(&panel, &QLocalSocket::disconnected, &panel, [peer]() { peer->quit(); });
  QObject::connect(&panel, &QLocalSocket::readyRead, &panel, [&panel, peer]() {
    while (panel.canReadLine()) {
      const auto request = QJsonDocument::fromJson(panel.readLine()).object();
      if (request.value("command") == "quit") {
        peer->quit();
        return;
      }
      peer->enqueueControl(request);
    }
  });
  QObject::connect(peer, &PeerApp::panelUpdate, &panel, [&panel](const QJsonObject &update) {
    if (panel.state() == QLocalSocket::ConnectedState)
      panel.write(QJsonDocument(update).toJson(QJsonDocument::Compact) + '\n');
  }, Qt::QueuedConnection);
  return true;
}

int main(int argc, char **argv)
{
#if defined(Q_OS_WIN)
  ArchMiscWindows::setInstanceWin32(GetModuleHandle(nullptr));
#endif

  QApplication::setApplicationName(QStringLiteral("%1 Core").arg(kAppName));
  QApplication app(argc, argv);

  Arch arch;
  arch.init();

  Log log;
  qInstallMessageHandler(qtMessageHandler);

  CoreArgParser parser(QCoreApplication::arguments());

  // Print any parser errors
  if (!parser.errorText().isEmpty()) {
    QTextStream(stdout) << parser.errorText() << "\n";
  }

  if (parser.help()) {
    showHelp(parser);
    return s_exitSuccess;
  }

  if (parser.version()) {
    QTextStream(stdout) << parser.versionText();
    return s_exitSuccess;
  }

  parser.parse();

  if (parser.peerMode() && parser.peerOptions().initializeOnly) {
    const auto options = parser.peerOptions();
    try {
      const auto fingerprint = deskflow::peer::prepareIdentity(options.trustedFingerprint);
      QTextStream(stdout) << "Peer identity: " << options.name << '\n'
                          << "SHA256: " << fingerprint << '\n'
                          << "Profile: " << options.stateDirectory << Qt::endl;
      return s_exitSuccess;
    } catch (const std::exception &error) {
      QTextStream(stderr) << "Peer identity initialization failed: " << error.what() << Qt::endl;
      return s_exitFailed;
    }
  }

  // Peer mode has its own profile and process lock; it must not share the
  // installed core's GUI IPC endpoint or process-control channel.
  QString instanceKey = kCoreBinName;
  if (parser.peerMode()) {
    const auto identity = parser.peerOptions().stateDirectory.toUtf8() + qgetenv("DISPLAY");
    instanceKey = "deskflow-peer-" + QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
  }
  QSharedMemory sharedMemory(instanceKey);

  // Attempt to attach first and detach in order to clean up stale shm chunks
  // This can happen if the previous instance was killed or crashed
  if (sharedMemory.attach())
    sharedMemory.detach();

  if (!sharedMemory.create(1) && parser.singleInstanceOnly()) {
    LOG_WARN("an instance of deskflow core is already running");
    return s_exitDuplicate;
  }

  EventQueue events;
  const auto processName = QFileInfo(argv[0]).fileName();

  App *coreApp = createApp(parser, events, processName);

  std::unique_ptr<QTemporaryDir> sessionTrust;
  QLocalSocket panel;
  if (parser.peerMode() && parser.peerOptions().managed) {
    const auto options = parser.peerOptions();
    sessionTrust = std::make_unique<QTemporaryDir>(QDir(options.stateDirectory).filePath("panel-XXXXXX"));
    if (!sessionTrust->isValid() || options.trustedFingerprint.isEmpty() ||
        !connectPanel(panel, static_cast<PeerApp *>(coreApp))) {
      delete coreApp;
      return s_exitFailed;
    }
    Settings::setPeerTrustDirectory(sessionTrust->path());
  } else if (!parser.peerMode()) {
    const auto ipcServer = new deskflow::core::ipc::CoreIpcServer(&app); // NOSONAR - Qt managed
    QObject::connect(
        ipcServer, &deskflow::core::ipc::IpcServer::stopProcessRequested, coreApp, &App::quit, Qt::DirectConnection
    );
    ipcServer->listen();
  }

  QThread coreThread;
  QObject::connect(&coreThread, &QThread::finished, &app, &QApplication::quit);
  coreApp->run(coreThread);

  int exitCode = QApplication::exec();
  coreThread.wait();

  if (exitCode == s_exitSuccess) {
    exitCode = coreApp->getExitCode();
  }
  panel.disconnect();
  delete coreApp;

  LOG_DEBUG("core exited, code: %d", exitCode);
  return exitCode;
}
