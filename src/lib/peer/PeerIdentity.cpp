/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerIdentity.h"

#include "common/Settings.h"
#include "net/FingerprintDatabase.h"
#include "net/SecureUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSslCertificate>
#include <QTemporaryFile>
#include <QTextStream>
#include <algorithm>
#include <stdexcept>

namespace deskflow::peer {

namespace {

Fingerprint parsePin(const QString &text)
{
  auto pin = text.trimmed();
  const bool separated = pin.size() == 95;
  if (!separated && pin.size() != 64) {
    throw std::invalid_argument("peer fingerprint must be a full SHA256 hexadecimal fingerprint");
  }

  for (qsizetype i = 0; i < pin.size(); ++i) {
    const auto c = pin.at(i).unicode();
    if (separated && i % 3 == 2) {
      if (c != ':') {
        throw std::invalid_argument("peer fingerprint has invalid SHA256 separators");
      }
    } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
      // QByteArray::fromHex alone would silently ignore non-hexadecimal input.
      throw std::invalid_argument("peer fingerprint contains a non-hexadecimal character");
    }
  }

  pin.remove(':');
  return {QCryptographicHash::Sha256, QByteArray::fromHex(pin.toLatin1())};
}

QByteArray certificateDigest(const QString &path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    throw std::runtime_error("could not read peer certificate: " + path.toStdString());
  }
  const auto certificates = QSslCertificate::fromData(file.readAll(), QSsl::Pem);
  if (certificates.size() != 1 || certificates.first().isNull()) {
    throw std::runtime_error("peer PEM must contain one valid certificate: " + path.toStdString());
  }
  const auto digest = certificates.first().digest(QCryptographicHash::Sha256);
  if (digest.size() != 32) {
    throw std::runtime_error("could not calculate peer certificate SHA256 fingerprint");
  }
  return digest;
}

void addPin(const QString &path, const Fingerprint &pin)
{
  FingerprintDatabase database;
  QFile existing(path);
  if (existing.exists()) {
    if (!existing.open(QIODevice::ReadOnly | QIODevice::Text)) {
      throw std::runtime_error("could not read peer trust database: " + path.toStdString());
    }
    QTextStream input(&existing);
    database.readStream(input);
    if (input.status() != QTextStream::Ok) {
      throw std::runtime_error("could not read peer trust database: " + path.toStdString());
    }
  }
  existing.close();
  if (database.isTrusted(pin)) {
    return;
  }
  database.addTrusted(pin);

  if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
    throw std::runtime_error("could not create peer trust database directory");
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    throw std::runtime_error("could not write peer trust database: " + path.toStdString());
  }
  QTextStream output(&file);
  const bool written = database.writeStream(output);
  output.flush();
  if (!written || output.status() != QTextStream::Ok || !file.commit()) {
    throw std::runtime_error("could not save peer trust database: " + path.toStdString());
  }
}

} // namespace

QString prepareIdentity(const QString &trustedFingerprint)
{
  // Reject a malformed explicit pin before touching the identity or either DB.
  const auto pin = trustedFingerprint.isEmpty() ? Fingerprint{} : parsePin(trustedFingerprint);
  const auto path = Settings::value(Settings::Security::Certificate).toString();
  if (path.isEmpty()) {
    throw std::runtime_error("peer certificate path is empty");
  }

  if (!QFileInfo::exists(path)) {
    const auto directory = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(directory)) {
      throw std::runtime_error("could not create peer certificate directory");
    }

    // QTemporaryFile creates a private file before the established generator
    // writes the key. Publish only a complete PEM, without replacing an identity.
    QTemporaryFile temporary(QDir(directory).filePath(QStringLiteral(".peer-identity-XXXXXX.pem")));
    if (!temporary.open() || !temporary.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
      throw std::runtime_error("could not create private peer certificate file");
    }
    const auto temporaryPath = temporary.fileName();
    temporary.close();
    generatePemSelfSignedCert(temporaryPath, std::max(2048, Settings::value(Settings::Security::KeySize).toInt()));
    certificateDigest(temporaryPath);
    if (!temporary.rename(path)) {
      throw std::runtime_error("could not publish peer certificate without replacing an existing identity");
    }
    temporary.setAutoRemove(false);
  }

  const auto digest = certificateDigest(path);
  if (pin.isValid()) {
    addPin(Settings::tlsTrustedClientsDb(), pin);
    addPin(Settings::tlsTrustedServersDb(), pin);
  }
  return formatSSLFingerprint(digest);
}

} // namespace deskflow::peer
