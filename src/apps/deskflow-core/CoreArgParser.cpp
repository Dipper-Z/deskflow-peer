/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "CoreArgParser.h"
#include "CoreArgs.h"

#include "common/Constants.h"
#include "common/ExitCodes.h"
#include "common/Settings.h"
#include "common/VersionInfo.h"
#include "deskflow/ProtocolTypes.h"

#include <QFileInfo>
#include <QHostInfo>
#include <QStandardPaths>

const QString CoreArgParser::s_headerText = QStringLiteral("%1: %2\n").arg(kCoreBinName, kDisplayVersion);

CoreArgParser::CoreArgParser(const QStringList &args)
{
  m_parser.setApplicationDescription(kAppDescription);
  m_parser.addPositionalArgument("coremode", "The mode to start in either: server, client, or peer", "coremode");

  m_parser.addOptions(CoreArgs::options);
  m_parser.setSingleDashWordOptionMode(QCommandLineParser::ParseAsLongOptions);
  m_parser.setOptionsAfterPositionalArgumentsMode(QCommandLineParser::ParseAsOptions);
  m_parser.parse(args);

  m_helpText = m_parser.helpText().replace("<executable_name>", kCoreBinName);
  m_helpText.replace("[options] coremode", "coremode [options]");

  m_singleInstance = !m_parser.isSet(CoreArgs::multiInstanceOption);
}

void CoreArgParser::parse()
{
  auto posArgs = m_parser.positionalArguments();
  if (posArgs.isEmpty()) {
    showHelpText();
    exit(s_exitSuccess);
  }

  const QString mode = posArgs.takeFirst();
  m_serverMode = (mode.compare("server", Qt::CaseInsensitive) == 0);
  m_clientMode = (mode.compare("client", Qt::CaseInsensitive) == 0);
  m_peerMode = (mode.compare("peer", Qt::CaseInsensitive) == 0);

  if ((!m_clientMode && !m_serverMode && !m_peerMode) || mode.isEmpty()) {
    showHelpText();
    exit(s_exitSuccess);
  }

  if (m_peerMode) {
    m_peerOptions.initializeOnly = m_parser.isSet(CoreArgs::peerInitOption);
    m_peerOptions.managed = m_parser.isSet(CoreArgs::peerManagedOption);
    m_peerAddress = m_parser.value(CoreArgs::peerOption);
    m_peerName = m_parser.isSet(CoreArgs::peerNameOption) ? m_parser.value(CoreArgs::peerNameOption) : QHostInfo::localHostName();
    m_peerEdge = m_parser.value(CoreArgs::peerEdgeOption).toLower();
    if ((!m_peerOptions.initializeOnly && m_peerAddress.isEmpty()) || m_peerName.isEmpty() ||
        m_peerName.toUtf8().size() > 128 ||
        !QStringList{"left", "right", "top", "bottom"}.contains(m_peerEdge)) {
      QTextStream(stderr) << "peer mode requires --peer <host:port>, a unique name, and a valid --peer-edge\n";
      exit(s_exitArgs);
    }
    m_peerOptions.address = m_peerAddress;
    m_peerOptions.name = m_peerName;
    m_peerOptions.edge = m_peerEdge;
    m_peerOptions.listenAddress = m_parser.value(CoreArgs::peerListenOption);
    m_peerOptions.trustedFingerprint = m_parser.value(CoreArgs::peerFingerprintOption);
    auto directory = m_parser.value(CoreArgs::peerStateDirectoryOption);
    if (directory.isEmpty())
      directory = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/deskflow-peer";
    m_peerOptions.stateDirectory = QDir(directory).absolutePath();
    Settings::setProfileDirectory(m_peerOptions.stateDirectory);
  }

  if (m_parser.isSet(CoreArgs::configOption)) {
    Settings::setSettingsFile(m_parser.value(CoreArgs::configOption));
  }
}

[[noreturn]] void CoreArgParser::showHelpText() const
{
  QTextStream(stdout) << helpText();
  exit(s_exitSuccess);
}

QString CoreArgParser::helpText() const
{
  return QStringLiteral("%1%2").arg(s_headerText, m_helpText);
}

QString CoreArgParser::versionText() const
{
  const static auto vString = QStringLiteral("%1 v%2, protocol v%3.%4\n%5\n");
  return vString.arg(
      kCoreBinName, kDisplayVersion, QString::number(kProtocolMajorVersion), QString::number(kProtocolMinorVersion),
      kCopyright
  );
}

QString CoreArgParser::errorText() const
{
  return m_parser.errorText();
}

bool CoreArgParser::help() const
{
  return m_parser.isSet(CoreArgs::helpOption);
}

bool CoreArgParser::version() const
{
  return m_parser.isSet(CoreArgs::versionOption);
}

bool CoreArgParser::serverMode() const
{
  return m_serverMode;
}

bool CoreArgParser::clientMode() const
{
  return m_clientMode;
}

bool CoreArgParser::singleInstanceOnly() const
{
  return m_singleInstance;
}

bool CoreArgParser::peerMode() const
{
  return m_peerMode;
}

QString CoreArgParser::peerAddress() const
{
  return m_peerAddress;
}

QString CoreArgParser::peerName() const
{
  return m_peerName;
}

QString CoreArgParser::peerEdge() const
{
  return m_peerEdge;
}

deskflow::peer::PeerOptions CoreArgParser::peerOptions() const
{
  return m_peerOptions;
}
