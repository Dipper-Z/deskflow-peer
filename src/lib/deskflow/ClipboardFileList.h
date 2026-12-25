/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

class ClipboardFileList
{
public:
  static std::vector<std::string> parse(std::string_view data)
  {
    std::vector<std::string> paths;
    std::size_t start = 0;
    while (start < data.size()) {
      const auto end = data.find('\0', start);
      const auto length = (end == std::string_view::npos ? data.size() : end) - start;
      if (length == 0) {
        break;
      }
      paths.emplace_back(data.substr(start, length));
      if (end == std::string_view::npos) {
        break;
      }
      start = end + 1;
    }
    return paths;
  }

  static std::string serialize(const std::vector<std::string> &paths)
  {
    std::string data;
    for (const auto &path : paths) {
      if (!path.empty() && path.find('\0') == std::string::npos) {
        data += path;
        data.push_back('\0');
      }
    }
    if (!data.empty()) {
      data.push_back('\0');
    }
    return data;
  }

  static std::string fromUriList(std::string_view uriList)
  {
    std::vector<std::string> paths;
    std::size_t start = 0;
    while (start < uriList.size()) {
      const auto end = uriList.find('\n', start);
      auto line = uriList.substr(start, (end == std::string_view::npos ? uriList.size() : end) - start);
      if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
      }
      if (!line.empty() && line.front() != '#') {
        std::string path;
        if (decodeFileUri(line, path)) {
          paths.push_back(std::move(path));
        }
      }
      if (end == std::string_view::npos) {
        break;
      }
      start = end + 1;
    }
    return serialize(paths);
  }

  static std::string toUriList(std::string_view fileList)
  {
    std::string uriList;
    for (const auto &path : parse(fileList)) {
      if (path.empty() || path.front() != '/') {
        continue;
      }
      uriList += "file://";
      for (const unsigned char byte : path) {
        if (isUnreserved(byte) || byte == '/') {
          uriList.push_back(static_cast<char>(byte));
        } else {
          constexpr char hex[] = "0123456789ABCDEF";
          uriList.push_back('%');
          uriList.push_back(hex[byte >> 4]);
          uriList.push_back(hex[byte & 0x0f]);
        }
      }
      uriList += "\r\n";
    }
    return uriList;
  }

private:
  static bool isUnreserved(unsigned char byte)
  {
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') ||
           byte == '-' || byte == '.' || byte == '_' || byte == '~';
  }

  static int hexValue(char value)
  {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
  }

  static bool decodeFileUri(std::string_view uri, std::string &path)
  {
    constexpr std::string_view prefix = "file://";
    if (uri.substr(0, prefix.size()) != prefix) {
      return false;
    }
    const auto pathStart = uri.find('/', prefix.size());
    if (pathStart == std::string_view::npos) {
      return false;
    }
    const auto authority = uri.substr(prefix.size(), pathStart - prefix.size());
    if (!authority.empty() && authority != "localhost") {
      return false;
    }
    const auto encodedPath = uri.substr(pathStart);
    path.clear();
    path.reserve(encodedPath.size());
    for (std::size_t index = 0; index < encodedPath.size(); ++index) {
      if (encodedPath[index] != '%') {
        if (encodedPath[index] == '\0') return false;
        path.push_back(encodedPath[index]);
        continue;
      }
      if (index + 2 >= encodedPath.size()) return false;
      const int high = hexValue(encodedPath[index + 1]);
      const int low = hexValue(encodedPath[index + 2]);
      if (high < 0 || low < 0) return false;
      const char byte = static_cast<char>((high << 4) | low);
      if (byte == '\0') return false;
      path.push_back(byte);
      index += 2;
    }
    return !path.empty() && path.front() == '/';
  }
};
