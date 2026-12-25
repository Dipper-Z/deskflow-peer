/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/MSWindowsClipboardFileListConverter.h"

#include "deskflow/ClipboardFileList.h"

#include <shellapi.h>
#include <shlobj.h>

#include <climits>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {
bool convertUtf8ToWide(const std::string &source, std::wstring &destination)
{
  if (source.empty() || source.size() > static_cast<std::size_t>(INT_MAX)) {
    return false;
  }
  const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, source.data(), static_cast<int>(source.size()),
                                         nullptr, 0);
  if (length <= 0) {
    return false;
  }
  destination.resize(static_cast<std::size_t>(length));
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, source.data(), static_cast<int>(source.size()),
                             destination.data(), length) == length;
}

std::string convertWideToUtf8(const wchar_t *source, int length, UINT codePage)
{
  if (length <= 0) {
    return {};
  }
  const DWORD flags = codePage == CP_UTF8 ? WC_ERR_INVALID_CHARS : 0;
  const int outputLength = WideCharToMultiByte(codePage, flags, source, length, nullptr, 0, nullptr, nullptr);
  if (outputLength <= 0) {
    return {};
  }
  std::string result(static_cast<std::size_t>(outputLength), '\0');
  if (WideCharToMultiByte(codePage, flags, source, length, result.data(), outputLength, nullptr, nullptr) !=
      outputLength) {
    return {};
  }
  return result;
}

std::string convertAnsiToUtf8(const char *source, int length)
{
  if (length <= 0) {
    return {};
  }
  const int wideLength = MultiByteToWideChar(CP_ACP, 0, source, length, nullptr, 0);
  if (wideLength <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(wideLength), L'\0');
  if (MultiByteToWideChar(CP_ACP, 0, source, length, wide.data(), wideLength) != wideLength) {
    return {};
  }
  return convertWideToUtf8(wide.data(), wideLength, CP_UTF8);
}
} // namespace

IClipboard::Format MSWindowsClipboardFileListConverter::getFormat() const
{
  return IClipboard::Format::FileList;
}

UINT MSWindowsClipboardFileListConverter::getWin32Format() const
{
  return CF_HDROP;
}

HANDLE MSWindowsClipboardFileListConverter::fromIClipboard(const std::string &data) const
{
  const auto paths = ClipboardFileList::parse(data);
  if (paths.empty()) {
    return nullptr;
  }

  std::vector<wchar_t> widePaths;
  for (const auto &path : paths) {
    std::wstring widePath;
    if (!convertUtf8ToWide(path, widePath)) {
      return nullptr;
    }
    widePaths.insert(widePaths.end(), widePath.begin(), widePath.end());
    widePaths.push_back(L'\0');
  }
  widePaths.push_back(L'\0');

  if (widePaths.size() > (std::numeric_limits<SIZE_T>::max() - sizeof(DROPFILES)) / sizeof(wchar_t)) {
    return nullptr;
  }
  const SIZE_T size = sizeof(DROPFILES) + widePaths.size() * sizeof(wchar_t);
  HGLOBAL globalData = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, size);
  if (globalData == nullptr) {
    return nullptr;
  }
  auto *bytes = static_cast<char *>(GlobalLock(globalData));
  if (bytes == nullptr) {
    GlobalFree(globalData);
    return nullptr;
  }

  auto *drop = reinterpret_cast<DROPFILES *>(bytes);
  drop->pFiles = sizeof(DROPFILES);
  drop->pt.x = 0;
  drop->pt.y = 0;
  drop->fNC = FALSE;
  drop->fWide = TRUE;
  std::memcpy(bytes + sizeof(DROPFILES), widePaths.data(), widePaths.size() * sizeof(wchar_t));
  GlobalUnlock(globalData);
  return globalData;
}

std::string MSWindowsClipboardFileListConverter::toIClipboard(HANDLE data) const
{
  const auto *bytes = static_cast<const char *>(GlobalLock(data));
  if (bytes == nullptr) {
    return {};
  }

  std::vector<std::string> paths;
  const SIZE_T size = GlobalSize(data);
  if (size >= sizeof(DROPFILES)) {
    const auto *drop = reinterpret_cast<const DROPFILES *>(bytes);
    SIZE_T offset = drop->pFiles;
    if (offset >= sizeof(DROPFILES) && offset < size) {
      if (drop->fWide && offset % sizeof(wchar_t) == 0) {
        const auto *widePaths = reinterpret_cast<const wchar_t *>(bytes + offset);
        const SIZE_T count = (size - offset) / sizeof(wchar_t);
        SIZE_T index = 0;
        while (index < count && widePaths[index] != L'\0') {
          const SIZE_T start = index;
          while (index < count && widePaths[index] != L'\0') {
            ++index;
          }
          if (index == count || index - start > static_cast<SIZE_T>(INT_MAX)) {
            break;
          }
          auto path = convertWideToUtf8(widePaths + start, static_cast<int>(index - start), CP_UTF8);
          if (path.empty()) {
            break;
          }
          paths.push_back(std::move(path));
          ++index;
        }
      } else if (!drop->fWide) {
        const auto *ansiPaths = bytes + offset;
        const SIZE_T count = size - offset;
        SIZE_T index = 0;
        while (index < count && ansiPaths[index] != '\0') {
          const SIZE_T start = index;
          while (index < count && ansiPaths[index] != '\0') {
            ++index;
          }
          if (index == count || index - start > static_cast<SIZE_T>(INT_MAX)) {
            break;
          }
          auto path = convertAnsiToUtf8(ansiPaths + start, static_cast<int>(index - start));
          if (path.empty()) {
            break;
          }
          paths.push_back(std::move(path));
          ++index;
        }
      }
    }
  }

  GlobalUnlock(data);
  return ClipboardFileList::serialize(paths);
}
