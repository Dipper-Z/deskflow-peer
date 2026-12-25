#pragma once

#include <QJsonObject>
#include <QLocalServer>
#include <QPointer>
#include <QProcess>
#include <QTcpServer>
#include <QUrl>

class QLocalSocket;
class QTcpSocket;

class PeerControlServer : public QObject
{
public:
  PeerControlServer(QString stateDirectory, QString listenAddress);
  ~PeerControlServer() override;

  bool start(QString *error);
  QUrl url() const { return m_url; }
  bool reopened() const { return !m_http.isListening(); }

private:
  bool initializeIdentity(QString *error);
  bool existingPeer() const;
  bool launchPeer(const QJsonObject &request, QString *error);
  bool saveSettings(QString *error);
  void acceptLocal();
  void readLocal(QLocalSocket *socket);
  void stopPeer();
  void peerFinished(int exitCode);
  void acceptConnections();
  void readRequest(QTcpSocket *socket);
  void handleRequest(QTcpSocket *socket, const QByteArray &method, const QByteArray &path, const QByteArray &body);
  void command(QTcpSocket *socket, const QString &action, const QJsonObject &fields);
  void waitForReply(QTcpSocket *socket);
  void respond(QTcpSocket *socket);
  void sendResponse(QTcpSocket *socket, int status, const QByteArray &contentType, const QByteArray &body);
  void sendError(QTcpSocket *socket, int status, const QString &message);

  QString m_peerBinary;
  QString m_stateDirectory;
  QString m_listenAddress;
  QString m_instance;
  QString m_settingsPath;
  QByteArray m_coreKey;
  QUrl m_url;
  QJsonObject m_state;
  QProcess m_process;
  QLocalServer m_local;
  QPointer<QLocalSocket> m_core;
  QTcpServer m_http;
  QPointer<QTcpSocket> m_pending;
  int m_serial = 0;
  bool m_stopping = false;
  bool m_exiting = false;
};
