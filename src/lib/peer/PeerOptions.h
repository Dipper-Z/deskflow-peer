/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>

namespace deskflow::peer {

struct PeerOptions
{
  QString address;
  QString name;
  QString edge = QStringLiteral("right");
  QString listenAddress = QStringLiteral(":24801");
  QString stateDirectory;
  QString trustedFingerprint;
  bool initializeOnly = false;
  bool managed = false;
};

} // namespace deskflow::peer
