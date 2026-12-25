/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/XWindowsClipboardFileListConverter.h"

#include "deskflow/ClipboardFileList.h"

#include <X11/Xatom.h>

XWindowsClipboardFileListConverter::XWindowsClipboardFileListConverter(Display *display)
    : m_atom(XInternAtom(display, "text/uri-list", False))
{
}

IClipboard::Format XWindowsClipboardFileListConverter::getFormat() const
{
  return IClipboard::Format::FileList;
}

Atom XWindowsClipboardFileListConverter::getAtom() const
{
  return m_atom;
}

int XWindowsClipboardFileListConverter::getDataSize() const
{
  return 8;
}

std::string XWindowsClipboardFileListConverter::fromIClipboard(const std::string &data) const
{
  return ClipboardFileList::toUriList(data);
}

std::string XWindowsClipboardFileListConverter::toIClipboard(const std::string &data) const
{
  return ClipboardFileList::fromUriList(data);
}
