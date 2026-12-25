/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerFileTransfer.h"

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace deskflow::peer {

namespace {

using DigestContext = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;

DigestContext makeDigestContext()
{
  DigestContext context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
  if (!context || EVP_DigestInit_ex(context.get(), EVP_sha256(), nullptr) != 1) {
    throw std::runtime_error("could not initialize SHA-256");
  }
  return context;
}

std::array<uint8_t, 32> finishDigest(EVP_MD_CTX *context)
{
  std::array<uint8_t, 32> digest{};
  unsigned int length = 0;
  if (EVP_DigestFinal_ex(context, digest.data(), &length) != 1 || length != digest.size()) {
    throw std::runtime_error("could not finalize SHA-256");
  }
  return digest;
}

std::array<uint8_t, 32> hashFile(const std::filesystem::path &path, uint64_t expectedSize)
{
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("could not open a clipboard file");
  }

  auto context = makeDigestContext();
  std::array<char, kFileTransferChunkSize> buffer{};
  uint64_t totalRead = 0;
  while (totalRead < expectedSize) {
    const auto requested = static_cast<std::streamsize>(
        std::min<uint64_t>(buffer.size(), expectedSize - totalRead)
    );
    input.read(buffer.data(), requested);
    if (input.gcount() != requested) {
      throw std::runtime_error("clipboard file changed while it was being read");
    }
    if (EVP_DigestUpdate(context.get(), buffer.data(), static_cast<std::size_t>(requested)) != 1) {
      throw std::runtime_error("could not hash a clipboard file");
    }
    totalRead += static_cast<uint64_t>(requested);
  }

  char extra = 0;
  input.read(&extra, 1);
  if (input.gcount() != 0 || input.bad() || (!input.eof() && input.fail())) {
    throw std::runtime_error("clipboard file changed while it was being read");
  }
  return finishDigest(context.get());
}

std::string pathToUtf8(const std::filesystem::path &path)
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

std::string randomSuffix()
{
  std::array<unsigned char, 16> bytes{};
  if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
    throw std::runtime_error("could not generate a private file-transfer directory name");
  }
  static constexpr char hex[] = "0123456789abcdef";
  std::string result;
  result.reserve(bytes.size() * 2);
  for (const auto byte : bytes) {
    result.push_back(hex[byte >> 4]);
    result.push_back(hex[byte & 0x0f]);
  }
  return result;
}

void setPrivateDirectoryPermissions(const std::filesystem::path &path)
{
#if !defined(_WIN32)
  std::error_code error;
  std::filesystem::permissions(
      path, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, error
  );
  if (error) {
    throw std::runtime_error("could not make the file-transfer cache private");
  }
#else
  static_cast<void>(path);
#endif
}

void setPrivateFilePermissions(const std::filesystem::path &path)
{
#if !defined(_WIN32)
  std::error_code error;
  std::filesystem::permissions(
      path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
      std::filesystem::perm_options::replace, error
  );
  if (error) {
    throw std::runtime_error("could not make a received file private");
  }
#else
  static_cast<void>(path);
#endif
}

void validateSource(const std::filesystem::path &path, uint64_t &size)
{
  std::error_code error;
  const auto status = std::filesystem::symlink_status(path, error);
  if (error || std::filesystem::is_symlink(status) || !std::filesystem::is_regular_file(status)) {
    throw std::runtime_error("clipboard entries must be regular files, not directories or symbolic links");
  }
  size = std::filesystem::file_size(path, error);
  if (error) {
    throw std::runtime_error("could not determine clipboard file size");
  }
}

bool digestMatches(const std::array<uint8_t, 32> &actual, const std::array<uint8_t, 32> &expected)
{
  return std::equal(actual.begin(), actual.end(), expected.begin());
}

} // namespace

class PeerFileSender::Impl
{
public:
  explicit Impl(const std::vector<std::string> &paths)
  {
    if (paths.empty() || paths.size() > kMaxFileTransferFiles) {
      throw std::runtime_error("clipboard file selection must contain 1 to 256 files");
    }

    m_paths.reserve(paths.size());
    m_files.reserve(paths.size());
    uint64_t totalBytes = 0;
    for (const auto &pathText : paths) {
      if (pathText.empty() || pathText.find('\0') != std::string::npos) {
        throw std::runtime_error("clipboard contains an invalid file path");
      }
      auto path = pathFromUtf8(pathText);
      std::error_code error;
      path = std::filesystem::absolute(path, error).lexically_normal();
      if (error) {
        throw std::runtime_error("could not resolve a clipboard file path");
      }

      uint64_t size = 0;
      validateSource(path, size);
      if (size > kMaxFileTransferBytes - totalBytes) {
        throw std::runtime_error("clipboard file selection exceeds 128 MiB");
      }
      totalBytes += size;

      const auto filename = pathToUtf8(path.filename());
      PeerProtocol::FileInfo info{filename, size, hashFile(path, size)};
      m_paths.push_back(std::move(path));
      m_files.push_back(std::move(info));
    }

    PeerProtocol::fileTransferOfferPayload(1, m_files);
  }

  const std::vector<PeerProtocol::FileInfo> &files() const
  {
    return m_files;
  }

  bool done() const
  {
    return m_nextFile >= m_files.size();
  }

  std::optional<PeerFileChunk> nextChunk()
  {
    while (m_nextFile < m_files.size()) {
      openCurrentFile();
      const auto &info = m_files[m_nextFile];
      if (m_offset == info.size) {
        finishCurrentFile();
        continue;
      }

      const auto chunkSize = static_cast<std::streamsize>(
          std::min<uint64_t>(kFileTransferChunkSize, info.size - m_offset)
      );
      PeerFileChunk chunk{static_cast<uint16_t>(m_nextFile), m_offset, {}};
      chunk.data.resize(static_cast<std::size_t>(chunkSize));
      m_input.read(reinterpret_cast<char *>(chunk.data.data()), chunkSize);
      if (m_input.gcount() != chunkSize) {
        throw std::runtime_error("clipboard file changed while it was being sent");
      }
      if (EVP_DigestUpdate(m_digest.get(), chunk.data.data(), chunk.data.size()) != 1) {
        throw std::runtime_error("could not hash a clipboard file while sending");
      }
      m_offset += static_cast<uint64_t>(chunkSize);
      if (m_offset == info.size) {
        finishCurrentFile();
      }
      return chunk;
    }
    return std::nullopt;
  }

private:
  void openCurrentFile()
  {
    if (m_input.is_open()) {
      return;
    }
    const auto &path = m_paths[m_nextFile];
    uint64_t size = 0;
    validateSource(path, size);
    if (size != m_files[m_nextFile].size) {
      throw std::runtime_error("clipboard file changed after preflight");
    }
    m_input.open(path, std::ios::binary);
    if (!m_input) {
      throw std::runtime_error("could not open a clipboard file for transfer");
    }
    m_digest = makeDigestContext();
  }

  void finishCurrentFile()
  {
    char extra = 0;
    m_input.read(&extra, 1);
    if (m_input.gcount() != 0 || m_input.bad() || (!m_input.eof() && m_input.fail())) {
      throw std::runtime_error("clipboard file changed while it was being sent");
    }
    const auto digest = finishDigest(m_digest.get());
    if (!digestMatches(digest, m_files[m_nextFile].sha256)) {
      throw std::runtime_error("clipboard file changed after preflight");
    }
    m_input.close();
    m_digest.reset();
    ++m_nextFile;
    m_offset = 0;
  }

  std::vector<std::filesystem::path> m_paths;
  std::vector<PeerProtocol::FileInfo> m_files;
  std::size_t m_nextFile = 0;
  uint64_t m_offset = 0;
  std::ifstream m_input;
  DigestContext m_digest{nullptr, EVP_MD_CTX_free};
};

PeerFileSender::PeerFileSender(const std::vector<std::string> &paths) : m_impl(std::make_unique<Impl>(paths))
{
}

PeerFileSender::PeerFileSender(PeerFileSender &&) noexcept = default;
PeerFileSender &PeerFileSender::operator=(PeerFileSender &&) noexcept = default;
PeerFileSender::~PeerFileSender() = default;

const std::vector<PeerProtocol::FileInfo> &PeerFileSender::files() const
{
  return m_impl->files();
}

bool PeerFileSender::done() const
{
  return m_impl->done();
}

std::optional<PeerFileChunk> PeerFileSender::nextChunk()
{
  return m_impl->nextChunk();
}

class PeerFileReceiver::Impl
{
public:
  explicit Impl(std::string cacheRoot) : m_cacheRoot(pathFromUtf8(cacheRoot))
  {
    if (cacheRoot.empty() || cacheRoot.find('\0') != std::string::npos) {
      throw std::invalid_argument("file-transfer cache path is invalid");
    }
    std::error_code error;
    m_cacheRoot = std::filesystem::absolute(m_cacheRoot, error).lexically_normal();
    if (error) {
      throw std::invalid_argument("file-transfer cache path is invalid");
    }
  }

  ~Impl()
  {
    cancel();
  }

  void begin(const PeerProtocol::FileTransferOfferInfo &offer)
  {
    if (m_active) {
      throw std::runtime_error("a file transfer is already active");
    }
    const auto encoded = PeerProtocol::fileTransferOfferPayload(offer.transferId, offer.files);
    const auto validated = PeerProtocol::parseFileTransferOffer(encoded);
    if (validated.totalBytes != offer.totalBytes) {
      throw ProtocolError("file-transfer offer total does not match its entries");
    }

    std::error_code error;
    auto cacheStatus = std::filesystem::symlink_status(m_cacheRoot, error);
    if (!error && std::filesystem::is_symlink(cacheStatus)) {
      throw std::runtime_error("file-transfer cache root must not be a symbolic link");
    }
    if (error == std::errc::no_such_file_or_directory) {
      error.clear();
    } else if (error) {
      throw std::runtime_error("could not inspect the file-transfer cache root");
    }
    std::filesystem::create_directories(m_cacheRoot, error);
    if (error || !std::filesystem::is_directory(m_cacheRoot)) {
      throw std::runtime_error("could not create the file-transfer cache");
    }
    cacheStatus = std::filesystem::symlink_status(m_cacheRoot, error);
    if (error || std::filesystem::is_symlink(cacheStatus) || !std::filesystem::is_directory(cacheStatus)) {
      throw std::runtime_error("file-transfer cache root must be a real directory");
    }
    setPrivateDirectoryPermissions(m_cacheRoot);

    m_files = validated.files;
    m_transferId = validated.transferId;
    m_totalBytes = validated.totalBytes;
    m_receivedTotal = 0;
    m_currentFile = 0;
    m_currentOffset = 0;

    try {
      m_stage = createUniqueDirectory("received-");
      for (const auto &info : m_files) {
        const auto path = m_stage / pathFromUtf8(info.name);
        std::ofstream output(path, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!output) {
          throw std::runtime_error("could not create a file in the transfer staging directory");
        }
        output.close();
        setPrivateFilePermissions(path);
      }
      m_active = true;
      advanceEmptyFiles();
    } catch (...) {
      removeStage();
      m_files.clear();
      throw;
    }
  }

  void writeChunk(const PeerProtocol::FileTransferChunkInfo &chunk)
  {
    try {
      if (!m_active || chunk.transferId != m_transferId) {
        throw ProtocolError("file-transfer chunk does not match the active transfer");
      }
      if (m_currentFile >= m_files.size() || chunk.fileIndex != m_currentFile ||
          chunk.offset != m_currentOffset) {
        throw ProtocolError("file-transfer chunks are out of order");
      }
      if (chunk.data.empty() || chunk.data.size() > kFileTransferChunkSize) {
        throw ProtocolError("file-transfer chunk size is invalid");
      }

      const auto &info = m_files[m_currentFile];
      const uint64_t dataSize = static_cast<uint64_t>(chunk.data.size());
      if (dataSize > info.size - m_currentOffset) {
        throw ProtocolError("file-transfer chunk exceeds the offered file size");
      }
      if (!m_digest) {
        m_digest = makeDigestContext();
      }

      std::ofstream output(m_stage / pathFromUtf8(info.name), std::ios::binary | std::ios::out | std::ios::app);
      if (!output) {
        throw std::runtime_error("could not open a file in the transfer staging directory");
      }
      output.write(reinterpret_cast<const char *>(chunk.data.data()), static_cast<std::streamsize>(chunk.data.size()));
      output.close();
      if (!output || EVP_DigestUpdate(m_digest.get(), chunk.data.data(), chunk.data.size()) != 1) {
        throw std::runtime_error("could not write or hash a received file");
      }

      m_currentOffset += dataSize;
      m_receivedTotal += dataSize;
      if (m_currentOffset == info.size) {
        const auto digest = finishDigest(m_digest.get());
        if (!digestMatches(digest, info.sha256)) {
          throw ProtocolError("received file SHA-256 does not match its offer");
        }
        m_digest.reset();
        ++m_currentFile;
        m_currentOffset = 0;
        advanceEmptyFiles();
      }
    } catch (...) {
      cancel();
      throw;
    }
  }

  std::vector<std::string> finish(uint32_t transferId)
  {
    try {
      if (!m_active || transferId != m_transferId) {
        throw ProtocolError("file-transfer finish does not match the active transfer");
      }
      if (m_currentFile != m_files.size() || m_receivedTotal != m_totalBytes) {
        throw ProtocolError("file-transfer finished before all offered bytes arrived");
      }

      const auto publishedDirectory = m_stage;
      m_stage.clear();
      m_active = false;

      std::vector<std::string> paths;
      paths.reserve(m_files.size());
      for (const auto &info : m_files) {
        paths.push_back(pathToUtf8(publishedDirectory / pathFromUtf8(info.name)));
      }
      m_files.clear();
      return paths;
    } catch (...) {
      cancel();
      throw;
    }
  }

  void abort(uint32_t transferId)
  {
    if (!m_active) {
      return;
    }
    if (transferId != m_transferId) {
      throw ProtocolError("file-transfer abort does not match the active transfer");
    }
    cancel();
  }

  void cancel() noexcept
  {
    m_digest.reset();
    removeStage();
    m_files.clear();
    m_active = false;
    m_transferId = 0;
    m_totalBytes = 0;
    m_receivedTotal = 0;
    m_currentFile = 0;
    m_currentOffset = 0;
  }

  bool active() const
  {
    return m_active;
  }

private:
  std::filesystem::path createUniqueDirectory(const std::string &prefix) const
  {
    for (unsigned int attempt = 0; attempt < 16; ++attempt) {
      const auto path = m_cacheRoot / pathFromUtf8(prefix + randomSuffix());
      std::error_code error;
      if (std::filesystem::create_directory(path, error)) {
        setPrivateDirectoryPermissions(path);
        return path;
      }
      if (error && error != std::errc::file_exists) {
        throw std::runtime_error("could not create a private transfer staging directory");
      }
    }
    throw std::runtime_error("could not allocate a unique transfer staging directory");
  }

  void advanceEmptyFiles()
  {
    const auto emptyDigest = finishDigest(makeDigestContext().get());
    while (m_currentFile < m_files.size() && m_files[m_currentFile].size == 0) {
      if (!digestMatches(emptyDigest, m_files[m_currentFile].sha256)) {
        throw ProtocolError("empty file SHA-256 does not match its offer");
      }
      ++m_currentFile;
    }
  }

  void removeStage() noexcept
  {
    if (!m_stage.empty()) {
      std::error_code error;
      std::filesystem::remove_all(m_stage, error);
      m_stage.clear();
    }
  }

  std::filesystem::path m_cacheRoot;
  std::filesystem::path m_stage;
  std::vector<PeerProtocol::FileInfo> m_files;
  uint32_t m_transferId = 0;
  uint64_t m_totalBytes = 0;
  uint64_t m_receivedTotal = 0;
  std::size_t m_currentFile = 0;
  uint64_t m_currentOffset = 0;
  DigestContext m_digest{nullptr, EVP_MD_CTX_free};
  bool m_active = false;
};

PeerFileReceiver::PeerFileReceiver(std::string cacheRoot) : m_impl(std::make_unique<Impl>(std::move(cacheRoot)))
{
}

PeerFileReceiver::PeerFileReceiver(PeerFileReceiver &&) noexcept = default;
PeerFileReceiver &PeerFileReceiver::operator=(PeerFileReceiver &&) noexcept = default;
PeerFileReceiver::~PeerFileReceiver() = default;

void PeerFileReceiver::begin(const PeerProtocol::FileTransferOfferInfo &offer)
{
  m_impl->begin(offer);
}

void PeerFileReceiver::writeChunk(const PeerProtocol::FileTransferChunkInfo &chunk)
{
  m_impl->writeChunk(chunk);
}

std::vector<std::string> PeerFileReceiver::finish(uint32_t transferId)
{
  return m_impl->finish(transferId);
}

void PeerFileReceiver::abort(uint32_t transferId)
{
  m_impl->abort(transferId);
}

void PeerFileReceiver::cancel() noexcept
{
  m_impl->cancel();
}

bool PeerFileReceiver::active() const
{
  return m_impl->active();
}

} // namespace deskflow::peer
