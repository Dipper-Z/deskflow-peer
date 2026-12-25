/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

//! Deskflow Peer Protocol v3 (DPP3).
/*!
Symmetric wire protocol used by deskflow's bidirectional peer mode. Distinct
from the Synergy protocol (which is asymmetric server->client) so that peer
mode can be developed without disturbing compatibility with Synergy 1,
Barrier, and Input Leap.
*/
namespace deskflow::peer {

// "DPP3" in big-endian wire order; also serves as a sync marker.
inline constexpr uint32_t kProtocolMagic = 0x44505033u;

// Currently supported protocol version. Bump on incompatible changes.
inline constexpr uint8_t kProtocolVersion = 3;

inline constexpr std::size_t kMaxPayloadSize = 64u * 1024u * 1024u;
inline constexpr std::size_t kMaxFileTransferFiles = 256;
inline constexpr std::size_t kMaxFileTransferBytes = 128u * 1024u * 1024u;
inline constexpr std::size_t kMaxFileNameBytes = 240;
inline constexpr std::size_t kFileTransferChunkSize = 64u * 1024u;

// Capability bit flags carried in the HELLO / HELLO_ACK caps field.
inline constexpr uint32_t kCapClipboard = 1u << 0;
inline constexpr uint32_t kCapFileTransfer = 1u << 1;
inline constexpr uint32_t kCapDragAndDrop = 1u << 2;
inline constexpr uint32_t kCapMultiMonitor = 1u << 3;

//! Reason field of a CLOSE message.
enum class CloseReason : uint8_t {
  Graceful = 0x00,
  ProtocolError = 0x01,
  Incompatible = 0x02,
  Busy = 0x03,
  AuthFailed = 0x04,
  UserRequested = 0x05,
};

//! Error code carried in an ERROR message.
enum class ErrorCode : uint16_t {
  None = 0x0000,
  ProtocolMismatch = 0x0001,
  IncompatibleCaps = 0x0002,
  AuthFailed = 0x0003,
  Internal = 0x0004,
};

//! Message type tag occupying the first payload byte of every frame.
enum class MessageType : uint8_t {
  Hello = 0x01,
  HelloAck = 0x02,
  Error = 0x03,

  MouseMoveAbs = 0x10,
  MouseMoveRel = 0x11,
  MouseButton = 0x12,
  MouseWheel = 0x13,

  KeyDown = 0x20,
  KeyUp = 0x21,
  KeyRepeat = 0x22,

  ScreenEnter = 0x30,
  ScreenLeave = 0x31,
  ScreenEnterAck = 0x32,

  ClipboardData = 0x40,
  ClipboardRequest = 0x41,

  FileTransferOffer = 0x50,
  FileTransferChunk = 0x51,
  FileTransferFinish = 0x52,
  FileTransferAbort = 0x53,
  FileTransferAck = 0x54,

  KeepAlive = 0xF0,
  KeepAliveAck = 0xF1,

  Close = 0xFF,
};

//! A decoded message: type tag plus opaque payload bytes.
struct Message {
  MessageType type;
  std::vector<uint8_t> payload;
};

//! Thrown when a frame fails to parse or violates the protocol limits.
class ProtocolError : public std::runtime_error
{
public:
  explicit ProtocolError(const std::string &what) : std::runtime_error(what)
  {
  }
};

//! Encoder / decoder for DPP3 frames.
class PeerProtocol
{
public:
  //! Encode a message into the wire format:
  //!   [4B magic 'DPP3'][4B NBO length][1B type][payload]
  static std::vector<uint8_t> encode(const Message &msg);

  //! Decode a single frame. Throws ProtocolError on any malformed input.
  static Message decode(const uint8_t *data, std::size_t len);

  // ---- Typed payload builders ----

  //! HELLO / HELLO_ACK payload.
  static std::vector<uint8_t> helloPayload(const std::string &name, uint16_t screenW, uint16_t screenH, uint32_t caps);

  //! ERROR payload.
  static std::vector<uint8_t> errorPayload(ErrorCode code, const std::string &message);

  //! MOUSE_MOVE_ABS payload.
  static std::vector<uint8_t> mouseMoveAbsPayload(uint16_t x, uint16_t y);

  //! MOUSE_MOVE_REL payload.
  static std::vector<uint8_t> mouseMoveRelPayload(int16_t dx, int16_t dy);

  //! MOUSE_BUTTON payload.
  static std::vector<uint8_t> mouseButtonPayload(uint8_t button, uint8_t pressed);

  //! MOUSE_WHEEL payload.
  static std::vector<uint8_t> mouseWheelPayload(int16_t dx, int16_t dy);

  //! Deskflow's existing semantic key ID, full modifier mask and source button.
  static std::vector<uint8_t> keyPayload(uint32_t key, uint32_t modifiers, uint16_t button = 1,
                                         uint16_t count = 1, const std::string &language = {});

  static std::vector<uint8_t> screenEnterPayload(uint32_t control, uint16_t x, uint16_t y, uint32_t modifiers);
  static std::vector<uint8_t> screenEnterAckPayload(uint32_t control, bool accepted);
  static std::vector<uint8_t> screenLeavePayload(uint32_t control);

  //! Prefix input payloads with the active control transaction, not just a direction.
  static std::vector<uint8_t> inputPayload(uint32_t control, const std::vector<uint8_t> &payload);

  //! CLIPBOARD_DATA payload.
  static std::vector<uint8_t>
  clipboardDataPayload(uint8_t id, uint32_t seq, const std::vector<uint8_t> &data);

  //! CLIPBOARD_REQUEST payload.
  static std::vector<uint8_t> clipboardRequestPayload(uint8_t id);

  struct FileInfo
  {
    std::string name;
    uint64_t size;
    std::array<uint8_t, 32> sha256;
  };
  static std::vector<uint8_t> fileTransferOfferPayload(uint32_t transferId, const std::vector<FileInfo> &files);
  static std::vector<uint8_t> fileTransferChunkPayload(
      uint32_t transferId, uint16_t fileIndex, uint64_t offset, const std::vector<uint8_t> &data
  );
  static std::vector<uint8_t> fileTransferFinishPayload(uint32_t transferId);
  static std::vector<uint8_t> fileTransferAbortPayload(uint32_t transferId, uint8_t reason);
  static std::vector<uint8_t> fileTransferAckPayload(uint32_t transferId);

  //! KEEPALIVE / KEEPALIVE_ACK payload.
  static std::vector<uint8_t> keepAlivePayload(uint32_t nonce);

  //! CLOSE payload.
  static std::vector<uint8_t> closePayload(CloseReason reason);

  // ---- Typed payload parsers ----

  struct HelloInfo
  {
    uint8_t version;
    std::string name;
    uint16_t screenW;
    uint16_t screenH;
    uint32_t caps;
  };
  static HelloInfo parseHello(const std::vector<uint8_t> &payload);

  struct ErrorInfo
  {
    ErrorCode code;
    std::string message;
  };
  static ErrorInfo parseError(const std::vector<uint8_t> &payload);

  struct MouseMoveAbsInfo
  {
    uint16_t x;
    uint16_t y;
  };
  static MouseMoveAbsInfo parseMouseMoveAbs(const std::vector<uint8_t> &payload);

  struct MouseMoveRelInfo
  {
    int16_t dx;
    int16_t dy;
  };
  static MouseMoveRelInfo parseMouseMoveRel(const std::vector<uint8_t> &payload);

  struct MouseButtonInfo
  {
    uint8_t button;
    uint8_t pressed;
  };
  static MouseButtonInfo parseMouseButton(const std::vector<uint8_t> &payload);

  struct MouseWheelInfo
  {
    int16_t dx;
    int16_t dy;
  };
  static MouseWheelInfo parseMouseWheel(const std::vector<uint8_t> &payload);

  struct KeyInfo
  {
    uint32_t key;
    uint32_t modifiers;
    uint16_t button;
    uint16_t count;
    std::string language;
  };
  static KeyInfo parseKey(const std::vector<uint8_t> &payload);

  struct ScreenEnterInfo
  {
    uint32_t control;
    uint16_t x;
    uint16_t y;
    uint32_t modifiers;
  };
  static ScreenEnterInfo parseScreenEnter(const std::vector<uint8_t> &payload);

  struct ScreenEnterAckInfo
  {
    uint32_t control;
    bool accepted;
  };
  static ScreenEnterAckInfo parseScreenEnterAck(const std::vector<uint8_t> &payload);
  static uint32_t parseScreenLeave(const std::vector<uint8_t> &payload);

  struct InputInfo
  {
    uint32_t control;
    std::vector<uint8_t> payload;
  };
  static InputInfo parseInput(const std::vector<uint8_t> &payload);

  struct ClipboardDataInfo
  {
    uint8_t id;
    uint32_t seq;
    std::vector<uint8_t> data;
  };
  static ClipboardDataInfo parseClipboardData(const std::vector<uint8_t> &payload);

  struct ClipboardRequestInfo
  {
    uint8_t id;
  };
  static ClipboardRequestInfo parseClipboardRequest(const std::vector<uint8_t> &payload);

  struct FileTransferOfferInfo
  {
    uint32_t transferId;
    uint64_t totalBytes;
    std::vector<FileInfo> files;
  };
  static FileTransferOfferInfo parseFileTransferOffer(const std::vector<uint8_t> &payload);

  struct FileTransferChunkInfo
  {
    uint32_t transferId;
    uint16_t fileIndex;
    uint64_t offset;
    std::vector<uint8_t> data;
  };
  static FileTransferChunkInfo parseFileTransferChunk(const std::vector<uint8_t> &payload);

  struct FileTransferControlInfo
  {
    uint32_t transferId;
    uint8_t reason;
  };
  static FileTransferControlInfo parseFileTransferFinish(const std::vector<uint8_t> &payload);
  static FileTransferControlInfo parseFileTransferAbort(const std::vector<uint8_t> &payload);
  static FileTransferControlInfo parseFileTransferAck(const std::vector<uint8_t> &payload);

  struct KeepAliveInfo
  {
    uint32_t nonce;
  };
  static KeepAliveInfo parseKeepAlive(const std::vector<uint8_t> &payload);

  struct CloseInfo
  {
    CloseReason reason;
  };
  static CloseInfo parseClose(const std::vector<uint8_t> &payload);
};

} // namespace deskflow::peer
