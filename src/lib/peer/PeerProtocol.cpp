/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerProtocol.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace deskflow::peer {

namespace {

// All multi-byte wire integers are big-endian (network byte order). These
// helpers keep the on-wire layout explicit and avoid any host-endian
// surprises when the same code runs on x86 and (in the future) big-endian
// targets.

inline void writeU8(std::vector<uint8_t> &buf, uint8_t v)
{
  buf.push_back(v);
}

inline void writeU16BE(std::vector<uint8_t> &buf, uint16_t v)
{
  buf.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
  buf.push_back(static_cast<uint8_t>(v & 0xffu));
}

inline void writeU32BE(std::vector<uint8_t> &buf, uint32_t v)
{
  buf.push_back(static_cast<uint8_t>((v >> 24) & 0xffu));
  buf.push_back(static_cast<uint8_t>((v >> 16) & 0xffu));
  buf.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
  buf.push_back(static_cast<uint8_t>(v & 0xffu));
}

inline void writeU64BE(std::vector<uint8_t> &buf, uint64_t v)
{
  for (int shift = 56; shift >= 0; shift -= 8) {
    buf.push_back(static_cast<uint8_t>((v >> shift) & 0xffu));
  }
}

inline void writeI16BE(std::vector<uint8_t> &buf, int16_t v)
{
  writeU16BE(buf, static_cast<uint16_t>(v));
}

inline void writeString(std::vector<uint8_t> &buf, const std::string &s)
{
  writeU32BE(buf, static_cast<uint32_t>(s.size()));
  buf.insert(buf.end(), s.begin(), s.end());
}

inline uint8_t readU8(const uint8_t *&p, const uint8_t *end)
{
  if (end - p < 1) {
    throw ProtocolError("readU8: underflow");
  }
  return *p++;
}

inline uint16_t readU16BE(const uint8_t *&p, const uint8_t *end)
{
  if (end - p < 2) {
    throw ProtocolError("readU16BE: underflow");
  }
  uint16_t v = static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
  p += 2;
  return v;
}

inline uint32_t readU32BE(const uint8_t *&p, const uint8_t *end)
{
  if (end - p < 4) {
    throw ProtocolError("readU32BE: underflow");
  }
  uint32_t v = (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
               (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
  p += 4;
  return v;
}

inline uint64_t readU64BE(const uint8_t *&p, const uint8_t *end)
{
  if (end - p < 8) {
    throw ProtocolError("readU64BE: underflow");
  }
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) {
    v = (v << 8) | p[i];
  }
  p += 8;
  return v;
}

inline int16_t readI16BE(const uint8_t *&p, const uint8_t *end)
{
  return static_cast<int16_t>(readU16BE(p, end));
}

inline std::string readString(const uint8_t *&p, const uint8_t *end)
{
  const uint32_t len = readU32BE(p, end);
  if (static_cast<std::size_t>(end - p) < len) {
    throw ProtocolError("readString: underflow");
  }
  std::string s(reinterpret_cast<const char *>(p), len);
  p += len;
  return s;
}

bool validPortableFileName(const std::string &name)
{
  if (name.empty() || name.size() > kMaxFileNameBytes || name == "." || name == ".." ||
      name.back() == '.' || name.back() == ' ') {
    return false;
  }

  std::string asciiBase;
  const auto dot = name.find('.');
  const auto baseEnd = dot == std::string::npos ? name.size() : dot;
  for (std::size_t i = 0; i < name.size();) {
    const auto first = static_cast<uint8_t>(name[i]);
    uint32_t codePoint = 0;
    std::size_t sequenceLength = 0;
    if (first <= 0x7f) {
      codePoint = first;
      sequenceLength = 1;
    } else if (first >= 0xc2 && first <= 0xdf) {
      codePoint = first & 0x1fu;
      sequenceLength = 2;
    } else if (first >= 0xe0 && first <= 0xef) {
      codePoint = first & 0x0fu;
      sequenceLength = 3;
    } else if (first >= 0xf0 && first <= 0xf4) {
      codePoint = first & 0x07u;
      sequenceLength = 4;
    } else {
      return false;
    }

    if (i + sequenceLength > name.size())
      return false;
    for (std::size_t j = 1; j < sequenceLength; ++j) {
      const auto continuation = static_cast<uint8_t>(name[i + j]);
      if ((continuation & 0xc0u) != 0x80u)
        return false;
      if (j == 1 && ((first == 0xe0 && continuation < 0xa0) || (first == 0xed && continuation > 0x9f) ||
                     (first == 0xf0 && continuation < 0x90) || (first == 0xf4 && continuation > 0x8f))) {
        return false;
      }
      codePoint = (codePoint << 6) | (continuation & 0x3fu);
    }

    if (codePoint <= 0x1fu || (codePoint >= 0x7fu && codePoint <= 0x9fu))
      return false;
    if (sequenceLength == 1) {
      const char c = static_cast<char>(first);
      if (c == '/' || c == '\\' || c == ':' || c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*')
        return false;
      if (i < baseEnd) {
        asciiBase.push_back(c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
      }
    } else if (i < baseEnd) {
      asciiBase.push_back('?');
    }
    i += sequenceLength;
  }

  if (asciiBase == "CON" || asciiBase == "PRN" || asciiBase == "AUX" || asciiBase == "NUL")
    return false;
  if (asciiBase.size() == 4 && (asciiBase.compare(0, 3, "COM") == 0 || asciiBase.compare(0, 3, "LPT") == 0) &&
      asciiBase[3] >= '1' && asciiBase[3] <= '9') {
    return false;
  }
  return true;
}

std::string portableNameKey(const std::string &name)
{
  std::string key = name;
  std::transform(key.begin(), key.end(), key.begin(), [](unsigned char value) {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : static_cast<char>(value);
  });
  return key;
}

void validateTransferId(uint32_t transferId, const char *context)
{
  if (transferId == 0)
    throw ProtocolError(std::string(context) + ": transfer ID must be nonzero");
}

} // namespace

std::vector<uint8_t> PeerProtocol::encode(const Message &msg)
{
  if (msg.payload.size() > kMaxPayloadSize) {
    throw ProtocolError("encode: payload exceeds kMaxPayloadSize");
  }

  // length = 1 byte type + payload bytes
  const uint32_t bodyLen = static_cast<uint32_t>(1u + msg.payload.size());

  std::vector<uint8_t> out;
  out.reserve(4u + 4u + bodyLen);
  writeU32BE(out, kProtocolMagic);
  writeU32BE(out, bodyLen);
  writeU8(out, static_cast<uint8_t>(msg.type));
  out.insert(out.end(), msg.payload.begin(), msg.payload.end());
  return out;
}

Message PeerProtocol::decode(const uint8_t *data, std::size_t len)
{
  if (data == nullptr) {
    throw ProtocolError("decode: null buffer");
  }
  if (len < 4u + 4u + 1u) {
    throw ProtocolError("decode: frame too short for header");
  }

  const uint8_t *p = data;
  const uint8_t *end = data + len;

  const uint32_t magic = readU32BE(p, end);
  if (magic != kProtocolMagic) {
    throw ProtocolError("decode: bad magic");
  }

  const uint32_t bodyLen = readU32BE(p, end);
  if (bodyLen < 1u) {
    throw ProtocolError("decode: body length must be >= 1");
  }
  if (bodyLen > 1u + kMaxPayloadSize) {
    throw ProtocolError("decode: body length exceeds kMaxPayloadSize");
  }
  if (static_cast<std::size_t>(end - p) != bodyLen) {
    throw ProtocolError("decode: frame length mismatch");
  }

  Message msg;
  msg.type = static_cast<MessageType>(readU8(p, end));
  const std::size_t payloadLen = bodyLen - 1u;
  msg.payload.assign(p, p + payloadLen);
  return msg;
}

// ---- Typed payload builders ----

std::vector<uint8_t> PeerProtocol::helloPayload(const std::string &name, uint16_t screenW, uint16_t screenH, uint32_t caps)
{
  std::vector<uint8_t> p;
  writeU8(p, kProtocolVersion);
  writeString(p, name);
  writeU16BE(p, screenW);
  writeU16BE(p, screenH);
  writeU32BE(p, caps);
  return p;
}

std::vector<uint8_t> PeerProtocol::errorPayload(ErrorCode code, const std::string &message)
{
  std::vector<uint8_t> p;
  writeU16BE(p, static_cast<uint16_t>(code));
  writeString(p, message);
  return p;
}

std::vector<uint8_t> PeerProtocol::mouseMoveAbsPayload(uint16_t x, uint16_t y)
{
  std::vector<uint8_t> p;
  writeU16BE(p, x);
  writeU16BE(p, y);
  return p;
}

std::vector<uint8_t> PeerProtocol::mouseMoveRelPayload(int16_t dx, int16_t dy)
{
  std::vector<uint8_t> p;
  writeI16BE(p, dx);
  writeI16BE(p, dy);
  return p;
}

std::vector<uint8_t> PeerProtocol::mouseButtonPayload(uint8_t button, uint8_t pressed)
{
  return {button, pressed};
}

std::vector<uint8_t> PeerProtocol::mouseWheelPayload(int16_t dx, int16_t dy)
{
  std::vector<uint8_t> p;
  writeI16BE(p, dx);
  writeI16BE(p, dy);
  return p;
}

std::vector<uint8_t> PeerProtocol::keyPayload(
    uint32_t key, uint32_t modifiers, uint16_t button, uint16_t count, const std::string &language)
{
  if (language.size() > 64)
    throw ProtocolError("keyPayload: language too long");
  std::vector<uint8_t> p;
  writeU32BE(p, key);
  writeU32BE(p, modifiers);
  writeU16BE(p, button);
  writeU16BE(p, count);
  writeString(p, language);
  return p;
}

std::vector<uint8_t> PeerProtocol::screenEnterPayload(uint32_t control, uint16_t x, uint16_t y, uint32_t modifiers)
{
  std::vector<uint8_t> p;
  writeU32BE(p, control);
  writeU16BE(p, x);
  writeU16BE(p, y);
  writeU32BE(p, modifiers);
  return p;
}

std::vector<uint8_t> PeerProtocol::screenEnterAckPayload(uint32_t control, bool accepted)
{
  auto p = screenLeavePayload(control);
  writeU8(p, accepted ? 1 : 0);
  return p;
}

std::vector<uint8_t> PeerProtocol::screenLeavePayload(uint32_t control)
{
  std::vector<uint8_t> p;
  writeU32BE(p, control);
  return p;
}

std::vector<uint8_t> PeerProtocol::inputPayload(uint32_t control, const std::vector<uint8_t> &payload)
{
  auto p = screenLeavePayload(control);
  p.insert(p.end(), payload.begin(), payload.end());
  return p;
}

std::vector<uint8_t> PeerProtocol::clipboardDataPayload(uint8_t id, uint32_t seq, const std::vector<uint8_t> &data)
{
  std::vector<uint8_t> p;
  writeU8(p, id);
  writeU32BE(p, seq);
  writeU32BE(p, static_cast<uint32_t>(data.size()));
  p.insert(p.end(), data.begin(), data.end());
  return p;
}

std::vector<uint8_t> PeerProtocol::clipboardRequestPayload(uint8_t id)
{
  return {id};
}

std::vector<uint8_t> PeerProtocol::fileTransferOfferPayload(uint32_t transferId, const std::vector<FileInfo> &files)
{
  validateTransferId(transferId, "fileTransferOfferPayload");
  if (files.empty() || files.size() > kMaxFileTransferFiles)
    throw ProtocolError("fileTransferOfferPayload: invalid file count");

  std::size_t totalBytes = 0;
  std::set<std::string> names;
  std::vector<uint8_t> payload;
  writeU32BE(payload, transferId);
  writeU16BE(payload, static_cast<uint16_t>(files.size()));
  for (const auto &file : files) {
    if (!validPortableFileName(file.name))
      throw ProtocolError("fileTransferOfferPayload: invalid file name");
    if (!names.insert(portableNameKey(file.name)).second)
      throw ProtocolError("fileTransferOfferPayload: duplicate file name");
    if (file.size > kMaxFileTransferBytes - totalBytes)
      throw ProtocolError("fileTransferOfferPayload: total size exceeds limit");
    totalBytes += static_cast<std::size_t>(file.size);

    writeU16BE(payload, static_cast<uint16_t>(file.name.size()));
    payload.insert(payload.end(), file.name.begin(), file.name.end());
    writeU64BE(payload, file.size);
    payload.insert(payload.end(), file.sha256.begin(), file.sha256.end());
  }
  if (payload.size() > kMaxPayloadSize)
    throw ProtocolError("fileTransferOfferPayload: payload exceeds limit");
  return payload;
}

std::vector<uint8_t> PeerProtocol::fileTransferChunkPayload(
    uint32_t transferId, uint16_t fileIndex, uint64_t offset, const std::vector<uint8_t> &data
)
{
  validateTransferId(transferId, "fileTransferChunkPayload");
  if (fileIndex >= kMaxFileTransferFiles || data.empty() || data.size() > kFileTransferChunkSize ||
      offset > kMaxFileTransferBytes || data.size() > kMaxFileTransferBytes - offset) {
    throw ProtocolError("fileTransferChunkPayload: invalid chunk bounds");
  }
  std::vector<uint8_t> payload;
  payload.reserve(4u + 2u + 8u + 4u + data.size());
  writeU32BE(payload, transferId);
  writeU16BE(payload, fileIndex);
  writeU64BE(payload, offset);
  writeU32BE(payload, static_cast<uint32_t>(data.size()));
  payload.insert(payload.end(), data.begin(), data.end());
  return payload;
}

std::vector<uint8_t> PeerProtocol::fileTransferFinishPayload(uint32_t transferId)
{
  validateTransferId(transferId, "fileTransferFinishPayload");
  std::vector<uint8_t> payload;
  writeU32BE(payload, transferId);
  return payload;
}

std::vector<uint8_t> PeerProtocol::fileTransferAbortPayload(uint32_t transferId, uint8_t reason)
{
  validateTransferId(transferId, "fileTransferAbortPayload");
  std::vector<uint8_t> payload;
  writeU32BE(payload, transferId);
  writeU8(payload, reason);
  return payload;
}

std::vector<uint8_t> PeerProtocol::fileTransferAckPayload(uint32_t transferId)
{
  validateTransferId(transferId, "fileTransferAckPayload");
  std::vector<uint8_t> payload;
  writeU32BE(payload, transferId);
  return payload;
}

std::vector<uint8_t> PeerProtocol::keepAlivePayload(uint32_t nonce)
{
  std::vector<uint8_t> p;
  writeU32BE(p, nonce);
  return p;
}

std::vector<uint8_t> PeerProtocol::closePayload(CloseReason reason)
{
  return {static_cast<uint8_t>(reason)};
}

// ---- Typed payload parsers ----

PeerProtocol::HelloInfo PeerProtocol::parseHello(const std::vector<uint8_t> &payload)
{
  if (payload.size() < 1u + 4u + 2u + 2u + 4u) {
    throw ProtocolError("parseHello: payload too short");
  }
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  HelloInfo info;
  info.version = readU8(p, end);
  info.name = readString(p, end);
  info.screenW = readU16BE(p, end);
  info.screenH = readU16BE(p, end);
  info.caps = readU32BE(p, end);
  if (p != end)
    throw ProtocolError("parseHello: trailing bytes");
  return info;
}

PeerProtocol::ErrorInfo PeerProtocol::parseError(const std::vector<uint8_t> &payload)
{
  if (payload.size() < 2u + 4u) {
    throw ProtocolError("parseError: payload too short");
  }
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  ErrorInfo info;
  info.code = static_cast<ErrorCode>(readU16BE(p, end));
  info.message = readString(p, end);
  return info;
}

PeerProtocol::MouseMoveAbsInfo PeerProtocol::parseMouseMoveAbs(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 4u) {
    throw ProtocolError("parseMouseMoveAbs: wrong size");
  }
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  MouseMoveAbsInfo info;
  info.x = readU16BE(p, end);
  info.y = readU16BE(p, end);
  return info;
}

PeerProtocol::MouseMoveRelInfo PeerProtocol::parseMouseMoveRel(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 4u) {
    throw ProtocolError("parseMouseMoveRel: wrong size");
  }
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  MouseMoveRelInfo info;
  info.dx = readI16BE(p, end);
  info.dy = readI16BE(p, end);
  return info;
}

PeerProtocol::MouseButtonInfo PeerProtocol::parseMouseButton(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 2u) {
    throw ProtocolError("parseMouseButton: wrong size");
  }
  MouseButtonInfo info;
  info.button = payload[0];
  info.pressed = payload[1];
  return info;
}

PeerProtocol::MouseWheelInfo PeerProtocol::parseMouseWheel(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 4u) {
    throw ProtocolError("parseMouseWheel: wrong size");
  }
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  MouseWheelInfo info;
  info.dx = readI16BE(p, end);
  info.dy = readI16BE(p, end);
  return info;
}

PeerProtocol::KeyInfo PeerProtocol::parseKey(const std::vector<uint8_t> &payload)
{
  if (payload.size() < 16u || payload.size() > 80u)
    throw ProtocolError("parseKey: wrong size");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  KeyInfo info;
  info.key = readU32BE(p, end);
  info.modifiers = readU32BE(p, end);
  info.button = readU16BE(p, end);
  info.count = readU16BE(p, end);
  info.language = readString(p, end);
  if (p != end || info.button == 0 || info.count == 0 || info.count > 1000)
    throw ProtocolError("parseKey: invalid key event");
  return info;
}

PeerProtocol::ScreenEnterInfo PeerProtocol::parseScreenEnter(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 12)
    throw ProtocolError("parseScreenEnter: wrong size");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  ScreenEnterInfo info;
  info.control = readU32BE(p, end);
  info.x = readU16BE(p, end);
  info.y = readU16BE(p, end);
  info.modifiers = readU32BE(p, end);
  return info;
}

PeerProtocol::ScreenEnterAckInfo PeerProtocol::parseScreenEnterAck(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 5 || payload[4] > 1)
    throw ProtocolError("parseScreenEnterAck: invalid acknowledgement");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  return {readU32BE(p, end), payload[4] != 0};
}

uint32_t PeerProtocol::parseScreenLeave(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 4)
    throw ProtocolError("parseScreenLeave: wrong size");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  return readU32BE(p, end);
}

PeerProtocol::InputInfo PeerProtocol::parseInput(const std::vector<uint8_t> &payload)
{
  if (payload.size() < 4)
    throw ProtocolError("parseInput: missing control transaction");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  const auto control = readU32BE(p, end);
  return {control, std::vector<uint8_t>(p, end)};
}

PeerProtocol::ClipboardDataInfo PeerProtocol::parseClipboardData(const std::vector<uint8_t> &payload)
{
  if (payload.size() < 1u + 4u + 4u) {
    throw ProtocolError("parseClipboardData: payload too short");
  }
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  ClipboardDataInfo info;
  info.id = readU8(p, end);
  info.seq = readU32BE(p, end);
  const uint32_t dataLen = readU32BE(p, end);
  if (static_cast<std::size_t>(end - p) != dataLen) {
    throw ProtocolError("parseClipboardData: length mismatch");
  }
  info.data.assign(p, p + dataLen);
  return info;
}

PeerProtocol::ClipboardRequestInfo PeerProtocol::parseClipboardRequest(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 1u) {
    throw ProtocolError("parseClipboardRequest: wrong size");
  }
  ClipboardRequestInfo info;
  info.id = payload[0];
  return info;
}

PeerProtocol::FileTransferOfferInfo PeerProtocol::parseFileTransferOffer(const std::vector<uint8_t> &payload)
{
  if (payload.size() < 6u)
    throw ProtocolError("parseFileTransferOffer: payload too short");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  FileTransferOfferInfo info{};
  info.transferId = readU32BE(p, end);
  validateTransferId(info.transferId, "parseFileTransferOffer");
  const uint16_t fileCount = readU16BE(p, end);
  if (fileCount == 0 || fileCount > kMaxFileTransferFiles)
    throw ProtocolError("parseFileTransferOffer: invalid file count");

  std::size_t totalBytes = 0;
  std::set<std::string> names;
  info.files.reserve(fileCount);
  for (uint16_t i = 0; i < fileCount; ++i) {
    const uint16_t nameLength = readU16BE(p, end);
    if (static_cast<std::size_t>(end - p) < static_cast<std::size_t>(nameLength) + 8u + 32u)
      throw ProtocolError("parseFileTransferOffer: truncated file entry");
    FileInfo file{};
    file.name.assign(reinterpret_cast<const char *>(p), nameLength);
    p += nameLength;
    file.size = readU64BE(p, end);
    if (!validPortableFileName(file.name))
      throw ProtocolError("parseFileTransferOffer: invalid file name");
    if (!names.insert(portableNameKey(file.name)).second)
      throw ProtocolError("parseFileTransferOffer: duplicate file name");
    if (file.size > kMaxFileTransferBytes - totalBytes)
      throw ProtocolError("parseFileTransferOffer: total size exceeds limit");
    totalBytes += static_cast<std::size_t>(file.size);
    std::copy(p, p + file.sha256.size(), file.sha256.begin());
    p += file.sha256.size();
    info.files.push_back(std::move(file));
  }
  if (p != end)
    throw ProtocolError("parseFileTransferOffer: trailing bytes");
  info.totalBytes = totalBytes;
  return info;
}

PeerProtocol::FileTransferChunkInfo PeerProtocol::parseFileTransferChunk(const std::vector<uint8_t> &payload)
{
  if (payload.size() < 18u)
    throw ProtocolError("parseFileTransferChunk: payload too short");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  FileTransferChunkInfo info{};
  info.transferId = readU32BE(p, end);
  validateTransferId(info.transferId, "parseFileTransferChunk");
  info.fileIndex = readU16BE(p, end);
  info.offset = readU64BE(p, end);
  const uint32_t dataLength = readU32BE(p, end);
  if (info.fileIndex >= kMaxFileTransferFiles || dataLength == 0 || dataLength > kFileTransferChunkSize ||
      static_cast<std::size_t>(end - p) != dataLength || info.offset > kMaxFileTransferBytes ||
      dataLength > kMaxFileTransferBytes - info.offset) {
    throw ProtocolError("parseFileTransferChunk: invalid chunk bounds");
  }
  info.data.assign(p, end);
  return info;
}

PeerProtocol::FileTransferControlInfo PeerProtocol::parseFileTransferFinish(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 4u)
    throw ProtocolError("parseFileTransferFinish: wrong size");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  FileTransferControlInfo info{readU32BE(p, end), 0};
  validateTransferId(info.transferId, "parseFileTransferFinish");
  return info;
}

PeerProtocol::FileTransferControlInfo PeerProtocol::parseFileTransferAbort(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 5u)
    throw ProtocolError("parseFileTransferAbort: wrong size");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  FileTransferControlInfo info{readU32BE(p, end), readU8(p, end)};
  validateTransferId(info.transferId, "parseFileTransferAbort");
  return info;
}

PeerProtocol::FileTransferControlInfo PeerProtocol::parseFileTransferAck(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 4u)
    throw ProtocolError("parseFileTransferAck: wrong size");
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  FileTransferControlInfo info{readU32BE(p, end), 0};
  validateTransferId(info.transferId, "parseFileTransferAck");
  return info;
}

PeerProtocol::KeepAliveInfo PeerProtocol::parseKeepAlive(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 4u) {
    throw ProtocolError("parseKeepAlive: wrong size");
  }
  const uint8_t *p = payload.data();
  const uint8_t *end = p + payload.size();
  KeepAliveInfo info;
  info.nonce = readU32BE(p, end);
  return info;
}

PeerProtocol::CloseInfo PeerProtocol::parseClose(const std::vector<uint8_t> &payload)
{
  if (payload.size() != 1u) {
    throw ProtocolError("parseClose: wrong size");
  }
  CloseInfo info;
  info.reason = static_cast<CloseReason>(payload[0]);
  return info;
}

} // namespace deskflow::peer
