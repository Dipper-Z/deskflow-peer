/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <string>
#include <string_view>

namespace deskflow {

bool isPngImage(std::string_view data);
std::string bitmapDibToPng(const std::string &dib);
std::string pngToBitmapDib(const std::string &png);

}
