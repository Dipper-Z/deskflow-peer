#include "PeerControlServer.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QSysInfo>
#include <QSharedMemory>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTimer>
#include <array>
#include <utility>

namespace {
constexpr qsizetype kMaxHeaderBytes = 8192;
constexpr qsizetype kMaxBodyBytes = 4096;
const QStringList edges{"left", "right", "top", "bottom"};
const QStringList switches{"keyboardEnabled", "clipboardEnabled", "fileEnabled"};
const QStringList savedKeys{"localName", "remoteAddress", "remoteFingerprint", "edge", "theme",
                            "keyboardEnabled", "clipboardEnabled", "fileEnabled"};

QByteArray randomKey()
{
  std::array<quint32, 8> words;
  QRandomGenerator::system()->generate(words.begin(), words.end());
  return QByteArray(reinterpret_cast<const char *>(words.data()), sizeof(words)).toHex();
}

QByteArray makeJson(const QJsonObject &object)
{
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QString normalizedFingerprint(QString fingerprint)
{
  static const QRegularExpression pattern("^(?:[a-fA-F0-9]{64}|(?:[a-fA-F0-9]{2}:){31}[a-fA-F0-9]{2})$");
  fingerprint = fingerprint.trimmed();
  if (!pattern.match(fingerprint).hasMatch())
    return {};
  return QString::fromLatin1(QByteArray::fromHex(fingerprint.remove(':').toLatin1()).toHex(':').toUpper());
}

bool validAddress(const QString &address)
{
  static const QRegularExpression pattern(
      R"(^([A-Za-z0-9.-]{1,253}|\[[a-fA-F0-9:]+\])(?::([0-9]{1,5}))?$)"
  );
  const auto match = pattern.match(address);
  if (!match.hasMatch())
    return false;
  const auto port = match.captured(2);
  if (!port.isEmpty() && (port.toUInt() == 0 || port.toUInt() > 65535))
    return false;
  const auto host = match.captured(1);
  if (host.startsWith('['))
    return !port.isEmpty() && QHostAddress(host.mid(1, host.size() - 2)).protocol() == QAbstractSocket::IPv6Protocol;
  static const QRegularExpression number("^[0-9.]+$");
  if (number.match(host).hasMatch())
    return host.count('.') == 3 && QHostAddress(host).protocol() == QAbstractSocket::IPv4Protocol;
  for (const auto &label : host.split('.')) {
    if (label.isEmpty() || label.size() > 63 || label.startsWith('-') || label.endsWith('-'))
      return false;
  }
  return true;
}

QJsonArray localAddresses(const QString &listen)
{
  const auto host = listen.section(':', 0, -2);
  const auto port = listen.section(':', -1);
  if (!host.isEmpty() && host != "0.0.0.0" && host != "[::]")
    return {listen};
  QJsonArray addresses;
  for (const auto &address : QNetworkInterface::allAddresses()) {
    if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback() && !address.isNull())
      addresses.append(address.toString() + ":" + port);
  }
  return addresses;
}

QByteArray statusText(int status)
{
  switch (status) {
  case 200: return "OK";
  case 400: return "Bad Request";
  case 403: return "Forbidden";
  case 404: return "Not Found";
  case 405: return "Method Not Allowed";
  case 409: return "Conflict";
  case 413: return "Payload Too Large";
  case 415: return "Unsupported Media Type";
  case 500: return "Internal Server Error";
  case 503: return "Service Unavailable";
  default: return "Error";
  }
}
}

PeerControlServer::PeerControlServer(QString stateDirectory, QString listenAddress)
    : m_stateDirectory(std::move(stateDirectory)), m_listenAddress(std::move(listenAddress)),
      m_settingsPath(QDir(m_stateDirectory).filePath("peer-ui.ini"))
{
  m_peerBinary = QDir(QCoreApplication::applicationDirPath()).filePath("deskflow-peer");
#if defined(Q_OS_WIN)
  m_peerBinary += ".exe";
#endif
  const auto identity = m_stateDirectory.toUtf8() + qgetenv("DISPLAY");
  m_instance = QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
  connect(&m_http, &QTcpServer::newConnection, this, &PeerControlServer::acceptConnections);
  connect(&m_local, &QLocalServer::newConnection, this, &PeerControlServer::acceptLocal);
  connect(&m_process, &QProcess::finished, this, &PeerControlServer::peerFinished);
  m_process.setStandardOutputFile(QProcess::nullDevice());
  m_process.setStandardErrorFile(QProcess::nullDevice());
  connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart)
      peerFinished(-1);
  });
}

PeerControlServer::~PeerControlServer()
{
  if (m_process.state() != QProcess::NotRunning) {
    stopPeer();
    m_process.waitForFinished(3000);
  }
}

bool PeerControlServer::existingPeer() const
{
  QSharedMemory existing("deskflow-peer-" + m_instance);
  if (existing.attach())
    existing.detach();
  return !existing.create(1) && existing.error() == QSharedMemory::AlreadyExists;
}

bool PeerControlServer::start(QString *error)
{
  if (!QDir().mkpath(m_stateDirectory) || !QFile::exists(m_peerBinary)) {
    *error = "无法创建配置目录，或同目录缺少 deskflow-peer 核心程序。";
    return false;
  }
  if (!validAddress(m_listenAddress.startsWith(':') ? "0.0.0.0" + m_listenAddress : m_listenAddress) ||
      !m_listenAddress.contains(':')) {
    *error = "监听地址无效，请使用 :24801 或 IP:端口。";
    return false;
  }
  auto name = "deskflow-panel-" + m_instance.left(32);
#if !defined(Q_OS_WIN)
  name = QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)).filePath(name);
#endif
  QLocalSocket previous;
  previous.connectToServer(name);
  if (previous.waitForConnected(500)) {
    previous.write("open\n");
    previous.waitForBytesWritten(500);
    previous.waitForReadyRead(3000);
    const QUrl address(QString::fromLatin1(previous.readLine().trimmed()));
    if (address.scheme() != "http" || address.host() != "127.0.0.1" || address.port() <= 0) {
      *error = "已打开的控制中心暂时没有响应。";
      return false;
    }
    m_url = address;
    return true;
  }
  if (previous.error() == QLocalSocket::ConnectionRefusedError)
    QLocalServer::removeServer(name);
  m_local.setSocketOptions(QLocalServer::UserAccessOption);
  if (!m_local.listen(name) || !m_http.listen(QHostAddress::LocalHost, 0)) {
    *error = "无法启动当前用户的本机控制通道。";
    return false;
  }
  m_url = QUrl(QStringLiteral("http://127.0.0.1:%1/%2/").arg(m_http.serverPort()).arg(QString::fromLatin1(randomKey())));
  QSettings settings(m_settingsPath, QSettings::IniFormat);
  m_state = {{"status", "idle"}, {"localName", QHostInfo::localHostName()}, {"remoteAddress", ""},
             {"remoteFingerprint", ""}, {"remoteName", ""}, {"edge", "right"}, {"theme", "system"},
             {"keyboardEnabled", true}, {"clipboardEnabled", true}, {"fileEnabled", true},
             {"supportsClipboard", false}, {"supportsFiles", false}, {"events", QJsonArray{}},
             {"latencyMs", -1}, {"connectedAt", 0}, {"detail", ""}, {"addresses", localAddresses(m_listenAddress)}};
  for (const auto &key : savedKeys) {
    if (settings.contains(key)) {
      const auto value = settings.value(key);
      m_state.insert(key, switches.contains(key) ? QJsonValue(value.toBool()) : QJsonValue(value.toString()));
    }
  }
  if (!edges.contains(m_state.value("edge").toString()))
    m_state.insert("edge", "right");
#if defined(Q_OS_WIN)
  m_state.insert("localOS", "Windows " + QSysInfo::productVersion());
#else
  m_state.insert("localOS", "Linux · X11");
#endif
  if (const auto *screen = QGuiApplication::primaryScreen()) {
    const auto size = screen->virtualSize();
    m_state.insert("localSize", QStringLiteral("%1 × %2").arg(size.width()).arg(size.height()));
  }
  if (existingPeer()) {
    m_state.insert("status", "busy");
    m_state.insert("detail", "该配置已用于命令行共享。控制中心不会中断它，请先退出旧程序，再重新打开控制中心。");
  } else if (!initializeIdentity(error)) {
    return false;
  }
  return true;
}

bool PeerControlServer::initializeIdentity(QString *error)
{
  QProcess process;
  process.start(m_peerBinary, {"peer", "--peer-init", "--peer-state-dir", m_stateDirectory});
  if (!process.waitForFinished(15000)) {
    *error = "无法启动本机身份服务，请检查核心程序与配置目录。";
    return false;
  }
  const auto output = QString::fromUtf8(process.readAllStandardOutput());
  const auto pin = normalizedFingerprint(output.section("SHA256: ", 1, 1).section('\n', 0, 0));
  if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || pin.isEmpty()) {
    *error = "无法准备本机身份，请检查配置目录和 TLS 组件。";
    return false;
  }
  m_state.insert("fingerprint", pin);
  return true;
}

bool PeerControlServer::saveSettings(QString *error)
{
  QSettings settings(m_settingsPath, QSettings::IniFormat);
  for (const auto &key : savedKeys)
    settings.setValue(key, m_state.value(key).toVariant());
  settings.sync();
  if (settings.status() == QSettings::NoError)
    return true;
  *error = "无法保存配置，请检查本机配置目录权限。";
  return false;
}

bool PeerControlServer::launchPeer(const QJsonObject &request, QString *error)
{
  const auto name = request.value("name").toString().trimmed();
  const auto address = request.value("address").toString().trimmed();
  const auto pin = normalizedFingerprint(request.value("fingerprint").toString());
  const auto edge = request.value("edge").toString();
  if (name.isEmpty() || name.toUtf8().size() > 128 || name.contains(QRegularExpression("[\\x00-\\x1f\\x7f]"))) {
    *error = "本机名称须为 1 至 128 个字节，不能包含控制字符。";
    return false;
  }
  if (!validAddress(address) || !edges.contains(edge)) {
    *error = "请检查对端地址、端口及屏幕方向。";
    return false;
  }
  if (pin.isEmpty() || pin == m_state.value("fingerprint").toString()) {
    *error = "请核对另一台电脑的完整 SHA-256 指纹，不能使用本机指纹。";
    return false;
  }
  if (existingPeer()) {
    *error = "已有 Peer 程序在使用此配置，请先关闭旧实例。";
    return false;
  }
  QTcpServer check;
  const auto bindHost = m_listenAddress.section(':', 0, -2);
  const auto host = bindHost.isEmpty() ? QHostAddress(QHostAddress::AnyIPv4) : QHostAddress(bindHost);
  if (!check.listen(host, m_listenAddress.section(':', -1).toUShort())) {
    *error = "共享端口已在使用或不可用。请先关闭旧的共享程序，避免重复接管键鼠。";
    return false;
  }
  check.close();
  const auto old = m_state;
  m_state.insert("localName", name);
  m_state.insert("remoteAddress", address);
  m_state.insert("remoteFingerprint", pin);
  m_state.insert("edge", edge);
  if (!saveSettings(error)) {
    m_state = old;
    return false;
  }
  if (old.value("remoteFingerprint") != m_state.value("remoteFingerprint"))
    m_state.insert("events", QJsonArray{});
  m_state.insert("status", "connecting");
  m_state.insert("detail", "");
  m_coreKey = randomKey();
  auto environment = QProcessEnvironment::systemEnvironment();
  environment.insert("DESKFLOW_PANEL_PIPE", m_local.serverName());
  environment.insert("DESKFLOW_PANEL_KEY", QString::fromLatin1(m_coreKey));
  m_process.setProcessEnvironment(environment);
  m_process.start(m_peerBinary, {"peer", "--peer-managed", "--peer-name", name, "--peer", address,
                                "--peer-listen", m_listenAddress, "--peer-edge", edge,
                                "--peer-fingerprint", pin, "--peer-state-dir", m_stateDirectory});
  return true;
}

void PeerControlServer::acceptLocal()
{
  while (m_local.hasPendingConnections()) {
    auto *socket = m_local.nextPendingConnection();
    socket->setReadBufferSize(8192);
    connect(socket, &QLocalSocket::readyRead, this, [this, socket]() { readLocal(socket); });
    connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    QTimer::singleShot(3000, socket, [this, socket]() {
      if (socket != m_core)
        socket->disconnectFromServer();
    });
    if (socket->bytesAvailable())
      readLocal(socket);
  }
}

void PeerControlServer::readLocal(QLocalSocket *socket)
{
  while (socket->canReadLine()) {
    const auto line = socket->readLine().trimmed();
    if (socket != m_core) {
      if (line == "open") {
        socket->write(m_url.toEncoded() + '\n');
        socket->disconnectFromServer();
        return;
      }
      if (m_core || m_coreKey.isEmpty() || line != m_coreKey) {
        socket->disconnectFromServer();
        return;
      }
      m_coreKey.clear();
      m_core = socket;
      if (m_stopping)
        stopPeer();
      continue;
    }
    auto update = QJsonDocument::fromJson(line).object();
    if (update.contains("activity")) {
      auto events = m_state.value("events").toArray();
      events.prepend(update.value("activity"));
      if (events.size() > 32)
        events.removeLast();
      m_state.insert("events", events);
      continue;
    }
    if (m_stopping)
      continue;
    const auto issue = update.take("issue").toString();
    if (issue == "fingerprint")
      m_state.insert("detail", "对端身份验证失败。请在设备设置中核对对端地址和完整的 SHA-256 指纹。");
    else if (issue == "name")
      m_state.insert("detail", "两台电脑的名称相同。请在设备设置中修改其中一台的名称。");
    else
      m_state.insert("detail", "");
    const auto id = update.take("id").toInt();
    for (auto entry = update.constBegin(); entry != update.constEnd(); ++entry)
      m_state.insert(entry.key(), entry.value());
    if (id > 0) {
      QString error;
      const bool saved = saveSettings(&error);
      if (id == m_serial && m_pending) {
        if (saved)
          respond(m_pending);
        else
          sendError(m_pending, 500, error);
        m_pending.clear();
      }
    }
  }
}

void PeerControlServer::stopPeer()
{
  m_stopping = true;
  m_state.insert("status", "stopping");
  if (m_core) {
    m_core->write("{\"command\":\"quit\"}\n");
    m_core->flush();
  }
}

void PeerControlServer::peerFinished(int exitCode)
{
  m_coreKey.clear();
  if (m_core)
    m_core->disconnectFromServer();
  m_core.clear();
  m_state.insert("status", m_stopping ? "paused" : "error");
  m_state.insert("detail", m_stopping ? "" : exitCode == 5 ? "已有程序在使用该配置。"
      : "共享核心未能运行。请检查两端名称、地址、端口和本机输入权限。");
  m_state.insert("connectedAt", 0);
  m_state.insert("latencyMs", -1);
  m_state.insert("supportsClipboard", false);
  m_state.insert("supportsFiles", false);
  m_state.insert("remoteName", "");
  m_state.insert("remoteSize", "");
  m_state.insert("transfer", "");
  m_stopping = false;
  if (m_pending) {
    respond(m_pending);
    m_pending.clear();
  }
  if (m_exiting)
    QTimer::singleShot(100, QCoreApplication::instance(), &QCoreApplication::quit);
}

void PeerControlServer::acceptConnections()
{
  while (m_http.hasPendingConnections()) {
    auto *socket = m_http.nextPendingConnection();
    socket->setReadBufferSize(kMaxHeaderBytes + kMaxBodyBytes + 5);
    connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { readRequest(socket); });
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    QTimer::singleShot(5000, socket, [socket]() {
      if (socket->state() != QAbstractSocket::UnconnectedState)
        socket->disconnectFromHost();
    });
    if (socket->bytesAvailable() > 0)
      readRequest(socket);
  }
}

void PeerControlServer::readRequest(QTcpSocket *socket)
{
  if (socket->property("handled").toBool())
    return;
  auto bytes = socket->property("requestBytes").toByteArray();
  bytes.append(socket->readAll());
  const auto headerEnd = bytes.indexOf("\r\n\r\n");
  if (headerEnd < 0) {
    if (bytes.size() > kMaxHeaderBytes)
      sendError(socket, 413, QStringLiteral("请求头过大。"));
    else
      socket->setProperty("requestBytes", bytes);
    return;
  }
  if (headerEnd > kMaxHeaderBytes) {
    sendError(socket, 413, QStringLiteral("请求头过大。"));
    return;
  }

  const auto header = bytes.left(headerEnd);
  const auto lines = header.split('\n');
  if (lines.isEmpty()) {
    sendError(socket, 400, QStringLiteral("无效 HTTP 请求。"));
    return;
  }
  const auto requestParts = lines.first().trimmed().split(' ');
  if (requestParts.size() != 3 || (requestParts[2] != "HTTP/1.1" && requestParts[2] != "HTTP/1.0")) {
    sendError(socket, 400, QStringLiteral("无效 HTTP 请求行。"));
    return;
  }
  QHash<QByteArray, QByteArray> headers;
  for (qsizetype i = 1; i < lines.size(); ++i) {
    auto line = lines.at(i).trimmed();
    if (line.isEmpty())
      continue;
    const auto separator = line.indexOf(':');
    if (separator <= 0) {
      sendError(socket, 400, QStringLiteral("无效 HTTP 请求头。"));
      return;
    }
    const auto name = line.left(separator).trimmed().toLower();
    if (headers.contains(name)) {
      sendError(socket, 400, QStringLiteral("重复 HTTP 请求头。"));
      return;
    }
    headers.insert(name, line.mid(separator + 1).trimmed());
  }
  if (headers.contains("transfer-encoding")) {
    sendError(socket, 400, QStringLiteral("不接受分块传输请求。"));
    return;
  }
  bool lengthValid = true;
  const auto bodyLength = headers.value("content-length", "0").toLongLong(&lengthValid);
  if (!lengthValid || bodyLength < 0) {
    sendError(socket, 400, QStringLiteral("无效请求长度。"));
    return;
  }
  if (bodyLength > kMaxBodyBytes) {
    sendError(socket, 413, QStringLiteral("请求内容过大。"));
    return;
  }
  const auto bodyOffset = headerEnd + 4;
  if (bytes.size() < bodyOffset + bodyLength) {
    socket->setProperty("requestBytes", bytes);
    return;
  }
  if (bytes.size() != bodyOffset + bodyLength) {
    sendError(socket, 400, QStringLiteral("每个连接只接受一个请求。"));
    return;
  }

  const auto host = headers.value("host").toLower();
  const auto expectedHost = QByteArray("127.0.0.1:") + QByteArray::number(m_http.serverPort());
  if (host != expectedHost) {
    sendError(socket, 403, QStringLiteral("仅允许本机控制请求。"));
    return;
  }
  if (headers.contains("origin") || requestParts[0] == "POST") {
    const auto expectedOrigin = QByteArray("http://") + expectedHost;
    if (headers.value("origin") != expectedOrigin) {
      sendError(socket, 403, QStringLiteral("跨来源控制请求已拒绝。"));
      return;
    }
  }
  if (requestParts[1].contains('?') || requestParts[1].contains('#')) {
    sendError(socket, 400, QStringLiteral("不接受带查询参数的路由。"));
    return;
  }
  if (requestParts[0] == "POST") {
    const auto contentType = headers.value("content-type").toLower().split(';').first().trimmed();
    if (contentType != "application/json") {
      sendError(socket, 415, QStringLiteral("控制请求必须使用 JSON。"));
      return;
    }
  }
  socket->setProperty("handled", true);
  handleRequest(socket, requestParts[0], requestParts[1], bytes.mid(bodyOffset, bodyLength));
}

void PeerControlServer::handleRequest(QTcpSocket *socket, const QByteArray &method, const QByteArray &path,
                                      const QByteArray &body)
{
  const auto root = m_url.path().toLatin1();
  if (!path.startsWith(root)) {
    sendError(socket, 404, "未找到本机界面资源。");
    return;
  }
  const auto route = path.mid(root.size());
  if (method == "GET") {
    if (route == "api/state") {
      respond(socket);
      return;
    }
    static const QHash<QByteArray, QByteArray> resources{
        {"index.html", "text/html; charset=utf-8"}, {"panel.js", "text/javascript; charset=utf-8"},
        {"panel.css", "text/css; charset=utf-8"}, {"mark.svg", "image/svg+xml"},
        {"dawn.svg", "image/svg+xml"}, {"sunset.svg", "image/svg+xml"}
    };
    const auto name = route.isEmpty() ? QByteArray("index.html") : route;
    if (!resources.contains(name)) {
      sendError(socket, 404, "未找到本机界面资源。");
      return;
    }
    QFile file(":/peer-ui/" + QString::fromLatin1(name));
    if (!file.open(QIODevice::ReadOnly)) {
      sendError(socket, 500, "无法读取内置界面资源。");
      return;
    }
    sendResponse(socket, 200, resources.value(name), file.readAll());
    return;
  }
  if (method != "POST" || !route.startsWith("api/")) {
    sendError(socket, 405, "不支持此请求方法。");
    return;
  }
  const auto document = QJsonDocument::fromJson(body);
  if (!document.isObject()) {
    sendError(socket, 400, "控制请求必须是 JSON 对象。");
    return;
  }
  command(socket, QString::fromLatin1(route.mid(4)), document.object());
}

void PeerControlServer::command(QTcpSocket *socket, const QString &action, const QJsonObject &fields)
{
  if (m_pending || m_stopping || m_exiting) {
    sendError(socket, 409, "上一个操作尚未完成，请稍后重试。");
    return;
  }
  const bool running = m_process.state() != QProcess::NotRunning;
  if (action == "pause" || action == "quit") {
    m_exiting = action == "quit";
    if (running) {
      waitForReply(socket);
      stopPeer();
      return;
    }
    if (m_exiting)
      QTimer::singleShot(100, QCoreApplication::instance(), &QCoreApplication::quit);
    respond(socket);
    return;
  }
  if (m_state.value("status") == "busy") {
    sendError(socket, 409, "请先退出旧的共享程序。");
    return;
  }
  QString error;
  if (action == "connect" || action == "resume") {
    if (running) {
      sendError(socket, 409, "请暂停共享后再修改连接。");
      return;
    }
    const QJsonObject saved{{"name", m_state.value("localName")}, {"address", m_state.value("remoteAddress")},
                            {"fingerprint", m_state.value("remoteFingerprint")}, {"edge", m_state.value("edge")}};
    if (!launchPeer(action == "connect" ? fields : saved, &error)) {
      sendError(socket, 400, error);
      return;
    }
  } else if (action == "clear") {
    m_state.insert("events", QJsonArray{});
  } else if (action == "settings" || action == "reclaim") {
    if (action == "settings") {
      for (auto entry = fields.constBegin(); entry != fields.constEnd(); ++entry) {
        const auto value = entry.value();
        const auto key = entry.key();
        if ((key == "edge" && edges.contains(value.toString())) || (switches.contains(key) && value.isBool()) ||
            (key == "theme" && (value == "light" || value == "dark" || value == "system")))
          continue;
        sendError(socket, 400, "设置项或取值无效。");
        return;
      }
    }
    if (action == "settings" && (!running || (fields.size() == 1 && fields.contains("theme")))) {
      const auto old = m_state;
      for (auto entry = fields.constBegin(); entry != fields.constEnd(); ++entry)
        m_state.insert(entry.key(), entry.value());
      if (!saveSettings(&error)) {
        m_state = old;
        sendError(socket, 500, error);
        return;
      }
    } else {
      if (!m_core || m_core->state() != QLocalSocket::ConnectedState) {
        sendError(socket, 409, "共享核心尚未就绪，请稍后重试。");
        return;
      }
      auto request = action == "reclaim" ? QJsonObject{} : fields;
      request.insert("command", action);
      waitForReply(socket);
      request.insert("id", m_serial);
      m_core->write(makeJson(request) + '\n');
      return;
    }
  } else {
    sendError(socket, 404, "未找到控制接口。");
    return;
  }
  respond(socket);
}

void PeerControlServer::waitForReply(QTcpSocket *socket)
{
  m_pending = socket;
  QTimer::singleShot(4000, this, [this, id = ++m_serial]() {
    if (id == m_serial && m_pending) {
      sendError(m_pending, 503, "共享核心尚未响应，请稍后检查当前状态。");
      m_pending.clear();
    }
  });
}

void PeerControlServer::respond(QTcpSocket *socket)
{
  sendResponse(socket, 200, "application/json; charset=utf-8", makeJson(m_state));
}

void PeerControlServer::sendResponse(QTcpSocket *socket, int status, const QByteArray &contentType,
                                     const QByteArray &body)
{
  QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " " + statusText(status) + "\r\n";
  response += "Content-Type: " + contentType + "\r\n";
  response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
  response += "Connection: close\r\n";
  response += "Cache-Control: no-store\r\n";
  response += "X-Content-Type-Options: nosniff\r\n";
  response += "X-Frame-Options: DENY\r\n";
  response += "Referrer-Policy: no-referrer\r\n";
  response += "Cross-Origin-Resource-Policy: same-origin\r\n";
  response += "Content-Security-Policy: default-src 'none'; style-src 'self'; script-src 'self'; connect-src 'self'; img-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'\r\n";
  response += "\r\n";
  response += body;
  socket->write(response);
  socket->disconnectFromHost();
}

void PeerControlServer::sendError(QTcpSocket *socket, int status, const QString &message)
{
  sendResponse(socket, status, "application/json; charset=utf-8",
               makeJson(QJsonObject{{QStringLiteral("error"), message}}));
}
