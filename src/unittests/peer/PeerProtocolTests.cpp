/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "PeerProtocolTests.h"

#include "peer/PeerProtocol.h"

#include <QTest>

#include <cstring>
#include <string>
#include <vector>

using deskflow::peer::CloseReason;
using deskflow::peer::ErrorCode;
using deskflow::peer::Message;
using deskflow::peer::MessageType;
using deskflow::peer::PeerProtocol;
using deskflow::peer::ProtocolError;
using deskflow::peer::kCapClipboard;
using deskflow::peer::kFileTransferChunkSize;
using deskflow::peer::kMaxFileTransferBytes;
using deskflow::peer::kMaxFileTransferFiles;
using deskflow::peer::kMaxPayloadSize;
using deskflow::peer::kProtocolVersion;

// Generic round-trip helper: build a message of the given type/payload,
// encode, decode, and verify the type + payload match.
static void checkRoundTrip(MessageType type, const std::vector<uint8_t> &payload)
{
  Message in{type, payload};
  auto wire = PeerProtocol::encode(in);
  QCOMPARE(static_cast<int>(wire.size()), static_cast<int>(9 + payload.size()));

  Message out = PeerProtocol::decode(wire.data(), wire.size());
  QCOMPARE(static_cast<int>(out.type), static_cast<int>(type));
  QCOMPARE(out.payload.size(), payload.size());
  if (out.payload.size() == payload.size()) {
    QCOMPARE(memcmp(out.payload.data(), payload.data(), payload.size()), 0);
  }
}

void PeerProtocolTests::helloRoundTrip()
{
  auto payload = PeerProtocol::helloPayload("linux", 1920, 1080, kCapClipboard);
  checkRoundTrip(MessageType::Hello, payload);
  auto info = PeerProtocol::parseHello(payload);
  QCOMPARE(info.version, kProtocolVersion);
  QCOMPARE(info.name, std::string("linux"));
  QCOMPARE(info.screenW, static_cast<uint16_t>(1920));
  QCOMPARE(info.screenH, static_cast<uint16_t>(1080));
  QCOMPARE(info.caps, static_cast<uint32_t>(kCapClipboard));
}

void PeerProtocolTests::helloAckRoundTrip()
{
  auto payload = PeerProtocol::helloPayload("win-laptop", 2560, 1440, 0);
  checkRoundTrip(MessageType::HelloAck, payload);
  auto info = PeerProtocol::parseHello(payload);
  QCOMPARE(info.name, std::string("win-laptop"));
  QCOMPARE(info.caps, static_cast<uint32_t>(0));
}

void PeerProtocolTests::errorRoundTrip()
{
  auto payload = PeerProtocol::errorPayload(ErrorCode::AuthFailed, "unknown fingerprint");
  checkRoundTrip(MessageType::Error, payload);
  auto info = PeerProtocol::parseError(payload);
  QCOMPARE(static_cast<int>(info.code), static_cast<int>(ErrorCode::AuthFailed));
  QCOMPARE(info.message, std::string("unknown fingerprint"));
}

void PeerProtocolTests::mouseMoveAbsRoundTrip()
{
  auto payload = PeerProtocol::mouseMoveAbsPayload(800, 600);
  checkRoundTrip(MessageType::MouseMoveAbs, payload);
  auto info = PeerProtocol::parseMouseMoveAbs(payload);
  QCOMPARE(info.x, static_cast<uint16_t>(800));
  QCOMPARE(info.y, static_cast<uint16_t>(600));
}

void PeerProtocolTests::mouseMoveRelRoundTrip()
{
  auto payload = PeerProtocol::mouseMoveRelPayload(10, 5);
  checkRoundTrip(MessageType::MouseMoveRel, payload);
  auto info = PeerProtocol::parseMouseMoveRel(payload);
  QCOMPARE(info.dx, static_cast<int16_t>(10));
  QCOMPARE(info.dy, static_cast<int16_t>(5));
}

void PeerProtocolTests::mouseMoveRelNegativeRoundTrip()
{
  // -1 must round-trip cleanly through the two's-complement BE encoding.
  auto payload = PeerProtocol::mouseMoveRelPayload(-1, -32768);
  checkRoundTrip(MessageType::MouseMoveRel, payload);
  auto info = PeerProtocol::parseMouseMoveRel(payload);
  QCOMPARE(info.dx, static_cast<int16_t>(-1));
  QCOMPARE(info.dy, static_cast<int16_t>(-32768));
}

void PeerProtocolTests::mouseButtonRoundTrip()
{
  auto payload = PeerProtocol::mouseButtonPayload(1, 1);
  checkRoundTrip(MessageType::MouseButton, payload);
  auto info = PeerProtocol::parseMouseButton(payload);
  QCOMPARE(info.button, static_cast<uint8_t>(1));
  QCOMPARE(info.pressed, static_cast<uint8_t>(1));
}

void PeerProtocolTests::mouseWheelRoundTrip()
{
  auto payload = PeerProtocol::mouseWheelPayload(0, -3);
  checkRoundTrip(MessageType::MouseWheel, payload);
  auto info = PeerProtocol::parseMouseWheel(payload);
  QCOMPARE(info.dx, static_cast<int16_t>(0));
  QCOMPARE(info.dy, static_cast<int16_t>(-3));
}

void PeerProtocolTests::keyDownRoundTrip()
{
  // evdev scancode 30 = KEY_A
  auto payload = PeerProtocol::keyPayload(30, 0x01); // modifiers bit 0 = Shift
  checkRoundTrip(MessageType::KeyDown, payload);
  auto info = PeerProtocol::parseKey(payload);
  QCOMPARE(info.key, static_cast<uint32_t>(30));
  QCOMPARE(info.modifiers, static_cast<uint32_t>(0x01));
}

void PeerProtocolTests::keyUpRoundTrip()
{
  auto payload = PeerProtocol::keyPayload(42, 0);
  checkRoundTrip(MessageType::KeyUp, payload);
  auto info = PeerProtocol::parseKey(payload);
  QCOMPARE(info.key, static_cast<uint32_t>(42));
}

void PeerProtocolTests::screenEnterEmptyPayload()
{
  checkRoundTrip(MessageType::ScreenEnter, {});
}

void PeerProtocolTests::screenLeaveEmptyPayload()
{
  checkRoundTrip(MessageType::ScreenLeave, {});
}

void PeerProtocolTests::clipboardDataRoundTrip()
{
  std::vector<uint8_t> data = {'h', 'e', 'l', 'l', 'o'};
  auto payload = PeerProtocol::clipboardDataPayload(0, 42, data);
  checkRoundTrip(MessageType::ClipboardData, payload);
  auto info = PeerProtocol::parseClipboardData(payload);
  QCOMPARE(info.id, static_cast<uint8_t>(0));
  QCOMPARE(info.seq, static_cast<uint32_t>(42));
  QCOMPARE(info.data, data);
}

void PeerProtocolTests::clipboardDataLargeRoundTrip()
{
  std::vector<uint8_t> data(8u * 1024u * 1024u, 0xAB);
  auto payload = PeerProtocol::clipboardDataPayload(1, 7, data);
  checkRoundTrip(MessageType::ClipboardData, payload);
  auto info = PeerProtocol::parseClipboardData(payload);
  QCOMPARE(info.data.size(), data.size());
  QCOMPARE(info.data.front(), static_cast<uint8_t>(0xAB));
  QCOMPARE(info.data.back(), static_cast<uint8_t>(0xAB));
}

void PeerProtocolTests::clipboardRequestRoundTrip()
{
  auto payload = PeerProtocol::clipboardRequestPayload(2);
  checkRoundTrip(MessageType::ClipboardRequest, payload);
  auto info = PeerProtocol::parseClipboardRequest(payload);
  QCOMPARE(info.id, static_cast<uint8_t>(2));
}

void PeerProtocolTests::fileTransferOfferRoundTrip()
{
  PeerProtocol::FileInfo first{"报告.txt", 5, {}};
  PeerProtocol::FileInfo second{"empty.bin", 0, {}};
  first.sha256[0] = 0x12;
  first.sha256[31] = 0xFE;
  second.sha256[15] = 0xA5;
  const std::vector<PeerProtocol::FileInfo> files{first, second};
  auto payload = PeerProtocol::fileTransferOfferPayload(0x12345678, files);
  checkRoundTrip(MessageType::FileTransferOffer, payload);
  const auto info = PeerProtocol::parseFileTransferOffer(payload);
  QCOMPARE(info.transferId, static_cast<uint32_t>(0x12345678));
  QCOMPARE(static_cast<qulonglong>(info.totalBytes), static_cast<qulonglong>(5));
  QCOMPARE(info.files.size(), files.size());
  QCOMPARE(info.files[0].name, first.name);
  QCOMPARE(static_cast<qulonglong>(info.files[0].size), static_cast<qulonglong>(first.size));
  QCOMPARE(memcmp(info.files[0].sha256.data(), first.sha256.data(), first.sha256.size()), 0);
  QCOMPARE(info.files[1].name, second.name);
  QCOMPARE(memcmp(info.files[1].sha256.data(), second.sha256.data(), second.sha256.size()), 0);
}

void PeerProtocolTests::fileTransferChunkRoundTrip()
{
  std::vector<uint8_t> data(kFileTransferChunkSize, 0xAB);
  auto payload = PeerProtocol::fileTransferChunkPayload(17, 2, 64, data);
  checkRoundTrip(MessageType::FileTransferChunk, payload);
  const auto info = PeerProtocol::parseFileTransferChunk(payload);
  QCOMPARE(info.transferId, static_cast<uint32_t>(17));
  QCOMPARE(info.fileIndex, static_cast<uint16_t>(2));
  QCOMPARE(static_cast<qulonglong>(info.offset), static_cast<qulonglong>(64));
  QCOMPARE(info.data, data);
}

void PeerProtocolTests::fileTransferControlRoundTrip()
{
  const auto finishPayload = PeerProtocol::fileTransferFinishPayload(42);
  checkRoundTrip(MessageType::FileTransferFinish, finishPayload);
  const auto finish = PeerProtocol::parseFileTransferFinish(finishPayload);
  QCOMPARE(finish.transferId, static_cast<uint32_t>(42));
  QCOMPARE(finish.reason, static_cast<uint8_t>(0));

  const auto abortPayload = PeerProtocol::fileTransferAbortPayload(43, 7);
  checkRoundTrip(MessageType::FileTransferAbort, abortPayload);
  const auto abort = PeerProtocol::parseFileTransferAbort(abortPayload);
  QCOMPARE(abort.transferId, static_cast<uint32_t>(43));
  QCOMPARE(abort.reason, static_cast<uint8_t>(7));

  const auto ackPayload = PeerProtocol::fileTransferAckPayload(44);
  checkRoundTrip(MessageType::FileTransferAck, ackPayload);
  const auto ack = PeerProtocol::parseFileTransferAck(ackPayload);
  QCOMPARE(ack.transferId, static_cast<uint32_t>(44));
  QCOMPARE(ack.reason, static_cast<uint8_t>(0));
}

void PeerProtocolTests::fileTransferRejectsInvalidOffers()
{
  PeerProtocol::FileInfo file{"file.txt", 1, {}};
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferOfferPayload(0, {file}));
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferOfferPayload(1, {}));

  auto invalidName = file;
  invalidName.name = "../escape.txt";
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferOfferPayload(1, {invalidName}));
  invalidName.name = "CON.txt";
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferOfferPayload(1, {invalidName}));

  auto duplicate = file;
  duplicate.name = "FILE.TXT";
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferOfferPayload(1, {file, duplicate}));

  auto oversized = file;
  oversized.size = kMaxFileTransferBytes + 1;
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferOfferPayload(1, {oversized}));

  std::vector<PeerProtocol::FileInfo> tooMany(kMaxFileTransferFiles + 1, file);
  for (std::size_t i = 0; i < tooMany.size(); ++i)
    tooMany[i].name = "file-" + std::to_string(i) + ".txt";
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferOfferPayload(1, tooMany));

  auto malformed = PeerProtocol::fileTransferOfferPayload(1, {file});
  malformed[8] = '.';
  malformed[9] = '.';
  malformed[10] = '/';
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::parseFileTransferOffer(malformed));
}

void PeerProtocolTests::fileTransferRejectsInvalidChunks()
{
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferChunkPayload(0, 0, 0, {1}));
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferChunkPayload(1, 0, 0, {}));
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::fileTransferChunkPayload(1, kMaxFileTransferFiles, 0, {1}));
  QVERIFY_THROWS_EXCEPTION(
      ProtocolError, PeerProtocol::fileTransferChunkPayload(1, 0, kMaxFileTransferBytes, {1})
  );

  auto malformed = PeerProtocol::fileTransferChunkPayload(1, 0, 0, {1, 2, 3});
  malformed[17] = 4;
  QVERIFY_THROWS_EXCEPTION(ProtocolError, PeerProtocol::parseFileTransferChunk(malformed));
}

void PeerProtocolTests::keepAliveRoundTrip()
{
  auto payload = PeerProtocol::keepAlivePayload(0xDEADBEEF);
  checkRoundTrip(MessageType::KeepAlive, payload);
  auto info = PeerProtocol::parseKeepAlive(payload);
  QCOMPARE(info.nonce, static_cast<uint32_t>(0xDEADBEEF));
}

void PeerProtocolTests::keepAliveAckRoundTrip()
{
  auto payload = PeerProtocol::keepAlivePayload(0x12345678);
  checkRoundTrip(MessageType::KeepAliveAck, payload);
  auto info = PeerProtocol::parseKeepAlive(payload);
  QCOMPARE(info.nonce, static_cast<uint32_t>(0x12345678));
}

void PeerProtocolTests::closeRoundTrip()
{
  auto payload = PeerProtocol::closePayload(CloseReason::UserRequested);
  checkRoundTrip(MessageType::Close, payload);
  auto info = PeerProtocol::parseClose(payload);
  QCOMPARE(static_cast<int>(info.reason), static_cast<int>(CloseReason::UserRequested));
}

void PeerProtocolTests::frameStartsWithDpp2Magic()
{
  Message in{MessageType::Hello, PeerProtocol::helloPayload("h", 1, 1, 0)};
  auto wire = PeerProtocol::encode(in);
  QVERIFY(wire.size() >= 4);
  QCOMPARE(static_cast<int>(wire[0]), static_cast<int>('D'));
  QCOMPARE(static_cast<int>(wire[1]), static_cast<int>('P'));
  QCOMPARE(static_cast<int>(wire[2]), static_cast<int>('P'));
  QCOMPARE(static_cast<int>(wire[3]), static_cast<int>('3'));
}

void PeerProtocolTests::decodeRejectsTruncatedFrame()
{
  Message in{MessageType::Hello, PeerProtocol::helloPayload("h", 1, 1, 0)};
  auto wire = PeerProtocol::encode(in);
  // strip the last byte
  wire.pop_back();
  QVERIFY_THROWS_EXCEPTION(ProtocolError, (void)PeerProtocol::decode(wire.data(), wire.size()));
}

void PeerProtocolTests::decodeRejectsBadMagic()
{
  std::vector<uint8_t> bad(16, 0);
  bad[0] = 'X';
  QVERIFY_THROWS_EXCEPTION(ProtocolError, (void)PeerProtocol::decode(bad.data(), bad.size()));

  auto previousVersion = PeerProtocol::encode({MessageType::Hello, PeerProtocol::helloPayload("h", 1, 1, 0)});
  previousVersion[3] = '2';
  QVERIFY_THROWS_EXCEPTION(ProtocolError, (void)PeerProtocol::decode(previousVersion.data(), previousVersion.size()));
}

void PeerProtocolTests::decodeRejectsOversizedBody()
{
  // Hand-craft a frame with body length > 1 + kMaxPayloadSize.
  std::vector<uint8_t> buf;
  auto pushU8 = [&](uint8_t v) { buf.push_back(v); };
  auto pushU32BE = [&](uint32_t v) {
    pushU8(static_cast<uint8_t>((v >> 24) & 0xff));
    pushU8(static_cast<uint8_t>((v >> 16) & 0xff));
    pushU8(static_cast<uint8_t>((v >> 8) & 0xff));
    pushU8(static_cast<uint8_t>(v & 0xff));
  };
  pushU32BE(0x44505033u);                                       // magic
  pushU32BE(static_cast<uint32_t>(1u + kMaxPayloadSize + 1u)); // too big
  pushU8(static_cast<uint8_t>(MessageType::Hello));
  buf.resize(buf.size() + 8, 0);

  QVERIFY_THROWS_EXCEPTION(ProtocolError, (void)PeerProtocol::decode(buf.data(), buf.size()));
}

void PeerProtocolTests::encodeRejectsOversizedPayload()
{
  std::vector<uint8_t> huge(kMaxPayloadSize + 1u, 0);
  Message in{MessageType::ClipboardData, huge};
  QVERIFY_THROWS_EXCEPTION(ProtocolError, (void)PeerProtocol::encode(in));
}

void PeerProtocolTests::frameIsBigEndianWireOrder()
{
  // payload = 0x0102 (BE 16-bit) so the encoded body should be 01 02.
  auto payload = PeerProtocol::mouseMoveAbsPayload(0x0102, 0x0304);
  Message in{MessageType::MouseMoveAbs, payload};
  auto wire = PeerProtocol::encode(in);
  QCOMPARE(static_cast<int>(wire[9]), static_cast<int>(0x01));
  QCOMPARE(static_cast<int>(wire[10]), static_cast<int>(0x02));
  QCOMPARE(static_cast<int>(wire[11]), static_cast<int>(0x03));
  QCOMPARE(static_cast<int>(wire[12]), static_cast<int>(0x04));
}

void PeerProtocolTests::allMessageTypesRoundTrip()
{
  // Smoke test that every defined message type can be encoded and decoded
  // even if we use the empty-payload form.
  const MessageType types[] = {
      MessageType::Hello,           MessageType::HelloAck,         MessageType::Error,
      MessageType::MouseMoveAbs,    MessageType::MouseMoveRel,     MessageType::MouseButton,
      MessageType::MouseWheel,      MessageType::KeyDown,          MessageType::KeyUp,
      MessageType::KeyRepeat,       MessageType::ScreenEnter,      MessageType::ScreenLeave,
      MessageType::ScreenEnterAck,  MessageType::ClipboardData,    MessageType::ClipboardRequest,
      MessageType::FileTransferOffer, MessageType::FileTransferChunk, MessageType::FileTransferFinish,
      MessageType::FileTransferAbort, MessageType::FileTransferAck, MessageType::KeepAlive,
      MessageType::KeepAliveAck,
      MessageType::Close,
  };
  for (auto t : types) {
    Message in{t, {}};
    auto wire = PeerProtocol::encode(in);
    Message out = PeerProtocol::decode(wire.data(), wire.size());
    QCOMPARE(static_cast<int>(out.type), static_cast<int>(t));
  }
}

QTEST_MAIN(PeerProtocolTests)
