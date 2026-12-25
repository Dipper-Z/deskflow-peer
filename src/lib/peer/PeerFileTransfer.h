/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "peer/PeerProtocol.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace deskflow::peer {

//! One bounded block from a local file. The source path never enters the wire payload.
struct PeerFileChunk
{
  uint16_t fileIndex;
  uint64_t offset;
  std::vector<uint8_t> data;
};

//! Preflights local file paths and streams their bytes in protocol-sized chunks.
//! Construction reads every file once to compute SHA-256 and can block; callers
//! should create it on a worker thread, then consume it from one thread.
class PeerFileSender
{
public:
  //! Paths are UTF-8. Directories, symbolic links, oversized selections and invalid names are rejected.
  explicit PeerFileSender(const std::vector<std::string> &paths);
  PeerFileSender(const PeerFileSender &) = delete;
  PeerFileSender &operator=(const PeerFileSender &) = delete;
  PeerFileSender(PeerFileSender &&) noexcept;
  PeerFileSender &operator=(PeerFileSender &&) noexcept;
  ~PeerFileSender();

  const std::vector<PeerProtocol::FileInfo> &files() const;
  bool done() const;
  //! Returns at most one 64 KiB block; source changes after preflight are detected.
  std::optional<PeerFileChunk> nextChunk();

private:
  class Impl;
  std::unique_ptr<Impl> m_impl;
};

//! Receives files into a private cache staging directory and publishes atomically on finish.
class PeerFileReceiver
{
public:
  //! cacheRoot is a UTF-8 path owned by the application/user, not a symlink.
  explicit PeerFileReceiver(std::string cacheRoot);
  PeerFileReceiver(const PeerFileReceiver &) = delete;
  PeerFileReceiver &operator=(const PeerFileReceiver &) = delete;
  PeerFileReceiver(PeerFileReceiver &&) noexcept;
  PeerFileReceiver &operator=(PeerFileReceiver &&) noexcept;
  ~PeerFileReceiver();

  void begin(const PeerProtocol::FileTransferOfferInfo &offer);
  void writeChunk(const PeerProtocol::FileTransferChunkInfo &chunk);
  //! Returns UTF-8 absolute paths after all bytes and digests have been verified.
  std::vector<std::string> finish(uint32_t transferId);
  void abort(uint32_t transferId);
  void cancel() noexcept;
  bool active() const;

private:
  class Impl;
  std::unique_ptr<Impl> m_impl;
};

} // namespace deskflow::peer
