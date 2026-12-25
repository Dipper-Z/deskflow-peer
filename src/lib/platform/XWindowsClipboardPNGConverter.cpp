/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/XWindowsClipboardPNGConverter.h"

#include "deskflow/ClipboardImageCodec.h"

XWindowsClipboardPNGConverter::XWindowsClipboardPNGConverter(Display *display)
    : m_atom(XInternAtom(display, "image/png", False))
{
}

IClipboard::Format XWindowsClipboardPNGConverter::getFormat() const
{
  return IClipboard::Format::Bitmap;
}

Atom XWindowsClipboardPNGConverter::getAtom() const
{
  return m_atom;
}

int XWindowsClipboardPNGConverter::getDataSize() const
{
  return 8;
}

std::string XWindowsClipboardPNGConverter::fromIClipboard(const std::string &dib) const
{
  return deskflow::bitmapDibToPng(dib);
}

std::string XWindowsClipboardPNGConverter::toIClipboard(const std::string &png) const
{
  return deskflow::pngToBitmapDib(png);
}
