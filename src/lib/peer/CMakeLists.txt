# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

# Bidirectional peer mode: a new wire protocol (DPP3) and the small set of
# helpers used by PeerBridge / PeerCoordinator. The peer
# library is intentionally standalone (no Qt, no platform deps) so it can be
# compiled and unit-tested on every host.
find_package(OpenSSL ${REQUIRED_OPENSSL_VERSION} REQUIRED COMPONENTS Crypto)

add_library(peer STATIC
  PeerProtocol.h
  PeerProtocol.cpp
  PeerFileTransfer.h
  PeerFileTransfer.cpp
  PeerCoordinator.h
  PeerCoordinator.cpp
  PeerOptions.h
  PeerProxy.h
  PeerProxy.cpp
)

target_link_libraries(peer PUBLIC OpenSSL::Crypto)

target_include_directories(peer
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/src/lib>
    $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/src/lib>
)
