/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/ClipboardImageCodec.h"

#include "base/Log.h"

#include <QBuffer>
#include <QByteArray>
#include <QImage>
#include <QtGlobal>

#include <cstdint>
#include <limits>

namespace deskflow {

namespace {
constexpr std::string_view kPngSignature{"\x89PNG\r\n\x1a\n", 8};
constexpr std::size_t kMaxDecodedBitmapBytes = 64u * 1024u * 1024u;
constexpr std::size_t kDibHeaderSize = 40;

uint16_t readU16LE(const uint8_t *data)
{
  return static_cast<uint16_t>(data[0]) | static_cast<uint16_t>(data[1] << 8);
}

uint32_t readU32LE(const uint8_t *data)
{
  return static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
         (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
}

int32_t readS32LE(const uint8_t *data)
{
  return static_cast<int32_t>(readU32LE(data));
}

void writeU16LE(std::string &data, std::size_t offset, uint16_t value)
{
  data[offset] = static_cast<char>(value & 0xffu);
  data[offset + 1] = static_cast<char>((value >> 8) & 0xffu);
}

void writeU32LE(std::string &data, std::size_t offset, uint32_t value)
{
  data[offset] = static_cast<char>(value & 0xffu);
  data[offset + 1] = static_cast<char>((value >> 8) & 0xffu);
  data[offset + 2] = static_cast<char>((value >> 16) & 0xffu);
  data[offset + 3] = static_cast<char>((value >> 24) & 0xffu);
}

uint32_t readU32BE(const uint8_t *data)
{
  return (static_cast<uint32_t>(data[0]) << 24) | (static_cast<uint32_t>(data[1]) << 16) |
         (static_cast<uint32_t>(data[2]) << 8) | static_cast<uint32_t>(data[3]);
}
}

bool isPngImage(std::string_view data)
{
  return data.size() >= kPngSignature.size() && data.substr(0, kPngSignature.size()) == kPngSignature;
}

std::string bitmapDibToPng(const std::string &dib)
{
  if (isPngImage(dib))
    return dib;
  if (dib.size() < kDibHeaderSize)
    return {};

  const auto *raw = reinterpret_cast<const uint8_t *>(dib.data());
  const auto headerSize = readU32LE(raw);
  const auto width = readS32LE(raw + 4);
  const auto signedHeight = readS32LE(raw + 8);
  const auto planes = readU16LE(raw + 12);
  const auto bitsPerPixel = readU16LE(raw + 14);
  const auto compression = readU32LE(raw + 16);
  if (headerSize < kDibHeaderSize || headerSize > dib.size() || width <= 0 || signedHeight == 0 ||
      signedHeight == std::numeric_limits<int32_t>::min() || planes != 1 ||
      (bitsPerPixel != 24 && bitsPerPixel != 32) || compression != 0) {
    return {};
  }

  const auto height = static_cast<uint32_t>(signedHeight < 0 ? -signedHeight : signedHeight);
  const auto rowBits = static_cast<uint64_t>(static_cast<uint32_t>(width)) * bitsPerPixel;
  const auto rowBytes = ((rowBits + 31u) / 32u) * 4u;
  if (rowBytes > kMaxDecodedBitmapBytes / height)
    return {};
  const auto pixelBytes = rowBytes * height;
  if (pixelBytes > kMaxDecodedBitmapBytes || pixelBytes > dib.size() - headerSize)
    return {};

  QImage image(width, static_cast<int>(height), QImage::Format_ARGB32);
  if (image.isNull())
    return {};

  const auto bytesPerPixel = bitsPerPixel / 8;
  bool hasAlpha = false;
  if (bitsPerPixel == 32) {
    for (uint32_t y = 0; y < height && !hasAlpha; ++y) {
      const auto sourceY = signedHeight > 0 ? height - y - 1u : y;
      const auto *row = raw + headerSize + sourceY * rowBytes;
      for (int32_t x = 0; x < width; ++x) {
        if (row[static_cast<std::size_t>(x) * bytesPerPixel + 3] != 0) {
          hasAlpha = true;
          break;
        }
      }
    }
  }

  for (uint32_t y = 0; y < height; ++y) {
    const auto sourceY = signedHeight > 0 ? height - y - 1u : y;
    const auto *sourceRow = raw + headerSize + sourceY * rowBytes;
    auto *destinationRow = reinterpret_cast<QRgb *>(image.scanLine(static_cast<int>(y)));
    for (int32_t x = 0; x < width; ++x) {
      const auto *pixel = sourceRow + static_cast<std::size_t>(x) * bytesPerPixel;
      const auto alpha = bitsPerPixel == 32 && hasAlpha ? pixel[3] : 255;
      destinationRow[x] = qRgba(pixel[2], pixel[1], pixel[0], alpha);
    }
  }

  QByteArray png;
  QBuffer buffer(&png);
  if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
    LOG_WARN("failed to encode clipboard bitmap as PNG");
    return {};
  }
  return std::string(png.constData(), static_cast<std::size_t>(png.size()));
}

std::string pngToBitmapDib(const std::string &png)
{
  if (!isPngImage(png) || png.size() < 24 || png.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    return {};
  const auto *raw = reinterpret_cast<const uint8_t *>(png.data());
  const auto width = readU32BE(raw + 16);
  const auto height = readU32BE(raw + 20);
  if (width == 0 || height == 0 || width > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()) ||
      height > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()) ||
      static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * 4u > kMaxDecodedBitmapBytes) {
    LOG_WARN("clipboard PNG dimensions exceed the supported bitmap size");
    return {};
  }

  const auto pngBytes = QByteArray::fromRawData(png.data(), static_cast<int>(png.size()));
  QImage image;
  if (!image.loadFromData(pngBytes, "PNG") || image.width() != static_cast<int>(width) ||
      image.height() != static_cast<int>(height)) {
    LOG_WARN("failed to decode clipboard PNG");
    return {};
  }
  image = image.convertToFormat(QImage::Format_ARGB32);
  if (image.isNull())
    return {};

  const auto pixelBytes = static_cast<std::size_t>(width) * height * 4u;
  std::string dib(kDibHeaderSize + pixelBytes, '\0');
  writeU32LE(dib, 0, static_cast<uint32_t>(kDibHeaderSize));
  writeU32LE(dib, 4, width);
  writeU32LE(dib, 8, static_cast<uint32_t>(-static_cast<int32_t>(height)));
  writeU16LE(dib, 12, 1);
  writeU16LE(dib, 14, 32);
  writeU32LE(dib, 16, 0);
  writeU32LE(dib, 20, static_cast<uint32_t>(pixelBytes));
  writeU32LE(dib, 24, 2835);
  writeU32LE(dib, 28, 2835);
  writeU32LE(dib, 32, 0);
  writeU32LE(dib, 36, 0);

  for (uint32_t y = 0; y < height; ++y) {
    const auto *sourceRow = reinterpret_cast<const QRgb *>(image.constScanLine(static_cast<int>(y)));
    auto *destinationRow = reinterpret_cast<uint8_t *>(&dib[kDibHeaderSize + static_cast<std::size_t>(y) * width * 4u]);
    for (uint32_t x = 0; x < width; ++x) {
      destinationRow[x * 4u] = static_cast<uint8_t>(qBlue(sourceRow[x]));
      destinationRow[x * 4u + 1] = static_cast<uint8_t>(qGreen(sourceRow[x]));
      destinationRow[x * 4u + 2] = static_cast<uint8_t>(qRed(sourceRow[x]));
      destinationRow[x * 4u + 3] = static_cast<uint8_t>(qAlpha(sourceRow[x]));
    }
  }
  return dib;
}

}
