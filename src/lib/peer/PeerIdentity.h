/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>

namespace deskflow::peer {

//! Generate a missing local PEM and return its uppercase, colon-separated SHA256.
/*!
Call only after Settings::setProfileDirectory() selects the isolated peer profile.
An existing identity is never replaced. A nonempty trustedFingerprint must be
exactly 32 hexadecimal bytes, either colon-separated or without separators; it
is explicitly added to both trusted-clients and trusted-servers in that profile.
An empty argument does not change trust. Unknown peers remain untrusted.

Throws std::invalid_argument for an invalid pin, and std::runtime_error for an
identity or trust-database I/O error. No sockets are opened.
*/
QString prepareIdentity(const QString &trustedFingerprint = {});

} // namespace deskflow::peer
