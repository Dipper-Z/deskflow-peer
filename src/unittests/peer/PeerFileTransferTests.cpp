/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerFileTransfer.h"

#include <QTemporaryDir>
#include <QTest>

#include <filesystem>
#include <fstream>
#include <algorithm>
#include <string>
#include <vector>

using deskflow::peer::PeerFileReceiver;
using deskflow::peer::PeerFileSender;
using deskflow::peer::PeerProtocol;
using deskflow::peer::ProtocolError;

namespace {

std::string utf8(const QString &value)
{
  const auto encoded = value.toUtf8();
  return std::string(encoded.constData(), static_cast<std::size_t>(encoded.size()));
}

std::string pathUtf8(const std::filesystem::path &path)
{
  const auto encoded = path.u8string();
  return std::string(reinterpret_cast<const char *>(encoded.data()), encoded.size());
}

std::filesystem::path pathFromUtf8(const std::string &path)
{
  std::u8string encoded;
  encoded.resize(path.size());
  std::transform(path.begin(), path.end(), encoded.begin(), [](unsigned char byte) {
    return static_cast<char8_t>(byte);
  });
  return std::filesystem::path(encoded);
}

void writeFile(const std::filesystem::path &path, const std::vector<uint8_t> &bytes)
{
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!output) {
    throw std::runtime_error("test file write failed");
  }
}

std::vector<uint8_t> readFile(const std::filesystem::path &path)
{
  std::ifstream input(path, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

bool isDirectoryEmpty(const std::filesystem::path &path)
{
  return !std::filesystem::exists(path) || std::filesystem::directory_iterator(path) == std::filesystem::directory_iterator();
}

} // namespace

class PeerFileTransferTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void roundTripsChunkedBinaryAndEmptyFiles();
  void rejectsDirectoriesAndMalformedOffers();
  void rejectsOutOfOrderAndHashMismatchAndCleansStaging();
  void abortRemovesStagingDirectory();
  void destructionRemovesStagingDirectory();
  void rejectsSymlinkCacheRoot();
};

void PeerFileTransferTests::roundTripsChunkedBinaryAndEmptyFiles()
{
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const std::filesystem::path sourceRoot(utf8(temporary.path()));
  const auto binaryPath = sourceRoot / "大文件.bin";
  const auto emptyPath = sourceRoot / "empty.dat";
  std::vector<uint8_t> expected(150u * 1024u + 19u);
  for (std::size_t index = 0; index < expected.size(); ++index) {
    expected[index] = static_cast<uint8_t>((index * 31u + 7u) & 0xffu);
  }
  writeFile(binaryPath, expected);
  writeFile(emptyPath, {});

  PeerFileSender sender({pathUtf8(binaryPath), pathUtf8(emptyPath)});
  QCOMPARE(sender.files().size(), static_cast<std::size_t>(2));
  QCOMPARE(sender.files()[0].name, std::string("大文件.bin"));
  QVERIFY(!sender.done());

  PeerFileReceiver receiver(utf8(temporary.path() + "/cache/deskflow-peer"));
  const auto offerPayload = PeerProtocol::fileTransferOfferPayload(91, sender.files());
  receiver.begin(PeerProtocol::parseFileTransferOffer(offerPayload));
  while (const auto chunk = sender.nextChunk()) {
    receiver.writeChunk({91, chunk->fileIndex, chunk->offset, chunk->data});
  }
  QVERIFY(sender.done());

  const auto receivedPaths = receiver.finish(91);
  QCOMPARE(receivedPaths.size(), static_cast<std::size_t>(2));
  QCOMPARE(readFile(pathFromUtf8(receivedPaths[0])), expected);
  QVERIFY(readFile(pathFromUtf8(receivedPaths[1])).empty());
  QVERIFY(!receiver.active());
}

void PeerFileTransferTests::rejectsDirectoriesAndMalformedOffers()
{
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const std::filesystem::path sourceRoot(utf8(temporary.path()));
  QVERIFY_THROWS_EXCEPTION(std::runtime_error, PeerFileSender({utf8(temporary.path())}));

  PeerFileReceiver receiver(utf8(temporary.path() + "/cache"));
  PeerProtocol::FileInfo invalid{"../escape.txt", 1, {}};
  PeerProtocol::FileTransferOfferInfo offer{1, 1, {invalid}};
  QVERIFY_THROWS_EXCEPTION(ProtocolError, receiver.begin(offer));
  QVERIFY(!receiver.active());
  QVERIFY(isDirectoryEmpty(sourceRoot / "cache"));
}

void PeerFileTransferTests::rejectsOutOfOrderAndHashMismatchAndCleansStaging()
{
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const std::filesystem::path sourceRoot(utf8(temporary.path()));
  const auto source = sourceRoot / "one.bin";
  writeFile(source, {1, 2});
  PeerFileSender sender({pathUtf8(source)});
  const auto cacheRoot = sourceRoot / "cache";

  PeerFileReceiver outOfOrder(pathUtf8(cacheRoot));
  outOfOrder.begin(PeerProtocol::parseFileTransferOffer(PeerProtocol::fileTransferOfferPayload(12, sender.files())));
  QVERIFY_THROWS_EXCEPTION(
      ProtocolError, outOfOrder.writeChunk({12, 0, 1, {1}})
  );
  QVERIFY(!outOfOrder.active());
  QVERIFY(isDirectoryEmpty(cacheRoot));

  auto corruptFiles = sender.files();
  corruptFiles[0].sha256[0] ^= 0xff;
  PeerFileReceiver badHash(pathUtf8(cacheRoot));
  badHash.begin(PeerProtocol::parseFileTransferOffer(PeerProtocol::fileTransferOfferPayload(13, corruptFiles)));
  QVERIFY_THROWS_EXCEPTION(
      ProtocolError, badHash.writeChunk({13, 0, 0, {1, 2}})
  );
  QVERIFY(!badHash.active());
  QVERIFY(isDirectoryEmpty(cacheRoot));
}

void PeerFileTransferTests::abortRemovesStagingDirectory()
{
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const std::filesystem::path sourceRoot(utf8(temporary.path()));
  const auto source = sourceRoot / "empty.bin";
  writeFile(source, {});
  PeerFileSender sender({pathUtf8(source)});
  const auto cacheRoot = sourceRoot / "cache";
  PeerFileReceiver receiver(pathUtf8(cacheRoot));
  receiver.begin(PeerProtocol::parseFileTransferOffer(PeerProtocol::fileTransferOfferPayload(44, sender.files())));
  QVERIFY(receiver.active());
  QVERIFY(!isDirectoryEmpty(cacheRoot));
  receiver.abort(44);
  QVERIFY(!receiver.active());
  QVERIFY(isDirectoryEmpty(cacheRoot));
}

void PeerFileTransferTests::rejectsSymlinkCacheRoot()
{
#if defined(_WIN32)
  QSKIP("symlink cache-root check is covered on POSIX");
#else
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const std::filesystem::path root(utf8(temporary.path()));
  const auto realCache = root / "real-cache";
  const auto cacheLink = root / "cache-link";
  std::filesystem::create_directory(realCache);
  std::filesystem::create_directory_symlink(realCache, cacheLink);

  const auto source = root / "one.bin";
  writeFile(source, {1});
  PeerFileSender sender({pathUtf8(source)});
  PeerFileReceiver receiver(pathUtf8(cacheLink));
  const auto offer = PeerProtocol::parseFileTransferOffer(PeerProtocol::fileTransferOfferPayload(77, sender.files()));
  QVERIFY_THROWS_EXCEPTION(std::runtime_error, receiver.begin(offer));
  QVERIFY(!receiver.active());
  QVERIFY(isDirectoryEmpty(realCache));
#endif
}

void PeerFileTransferTests::destructionRemovesStagingDirectory()
{
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const std::filesystem::path root(utf8(temporary.path()));
  const auto source = root / "unfinished.bin";
  writeFile(source, {1, 2, 3});
  PeerFileSender sender({pathUtf8(source)});
  const auto cacheRoot = root / "cache";
  {
    PeerFileReceiver receiver(pathUtf8(cacheRoot));
    receiver.begin(PeerProtocol::parseFileTransferOffer(PeerProtocol::fileTransferOfferPayload(99, sender.files())));
    QVERIFY(!isDirectoryEmpty(cacheRoot));
  }
  QVERIFY(isDirectoryEmpty(cacheRoot));
}

QTEST_MAIN(PeerFileTransferTests)
#include "PeerFileTransferTests.moc"
