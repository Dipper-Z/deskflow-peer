# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception

create_test(
  NAME PeerProtocolTests
  DEPENDS peer
  LIBS arch
  SOURCE PeerProtocolTests.cpp
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/src/lib/peer"
)

create_test(
  NAME PeerFileTransferTests
  DEPENDS peer
  SOURCE PeerFileTransferTests.cpp
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/src/lib/peer"
)

add_executable(PeerCoordinatorStandalone PeerCoordinatorStandalone.cpp)
target_link_libraries(PeerCoordinatorStandalone PRIVATE peer)
add_test(NAME PeerCoordinatorStandalone COMMAND PeerCoordinatorStandalone)
set_property(GLOBAL APPEND PROPERTY ${CMAKE_PROJECT_NAME}_tests PeerCoordinatorStandalone)
