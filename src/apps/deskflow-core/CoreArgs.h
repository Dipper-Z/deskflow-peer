/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QCommandLineOption>
/**
 * @brief The CoreArgs class
 * This class contains args for the CoreArgParser
 */
struct CoreArgs
{
  inline static const auto helpOption = QCommandLineOption({"h", "help"}, "Display Help on the command line");
  inline static const auto versionOption = QCommandLineOption({"v", "version"}, "Display version information");
  inline static const auto multiInstanceOption =
      QCommandLineOption("new-instance", "Skip the check for a running instance, always makes a new instance");
  inline static const auto configOption =
      QCommandLineOption({"s", "settings"}, "override configuration file to use", "configFile");

  // Peer mode options (DPP3)
  inline static const auto peerOption =
      QCommandLineOption("peer", "Peer mode: address of the peer (host:port)", "addr");
  inline static const auto peerNameOption =
      QCommandLineOption("peer-name", "Peer mode: this machine's peer name", "name");
  inline static const auto peerEdgeOption =
      QCommandLineOption("peer-edge", "Peer mode: edge the peer sits on: left/right/top/bottom (default right)", "edge",
                         "right");

  inline static const auto peerListenOption =
      QCommandLineOption("peer-listen", "Peer mode: local listen address (default :24801)", "addr", ":24801");
  inline static const auto peerStateDirectoryOption =
      QCommandLineOption("peer-state-dir", "Peer mode: isolated configuration and TLS identity directory", "directory");
  inline static const auto peerFingerprintOption =
      QCommandLineOption("peer-fingerprint", "Peer mode: explicitly trust the other machine's SHA-256 fingerprint", "sha256");
  inline static const auto peerInitOption =
      QCommandLineOption("peer-init", "Peer mode: prepare identity, print its fingerprint, then exit without capturing input");
  inline static const auto peerManagedOption =
      QCommandLineOption("peer-managed", "Peer mode: accept commands from the local Peer control panel");

  inline static const auto options = {helpOption, versionOption, multiInstanceOption, configOption,
                                     peerOption, peerNameOption, peerEdgeOption, peerListenOption,
                                     peerStateDirectoryOption, peerFingerprintOption, peerInitOption, peerManagedOption};
};
