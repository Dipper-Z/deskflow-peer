/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>

class PeerProtocolTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void helloRoundTrip();
  void helloAckRoundTrip();
  void errorRoundTrip();
  void mouseMoveAbsRoundTrip();
  void mouseMoveRelRoundTrip();
  void mouseMoveRelNegativeRoundTrip();
  void mouseButtonRoundTrip();
  void mouseWheelRoundTrip();
  void keyDownRoundTrip();
  void keyUpRoundTrip();
  void screenEnterEmptyPayload();
  void screenLeaveEmptyPayload();
  void clipboardDataRoundTrip();
  void clipboardDataLargeRoundTrip();
  void clipboardRequestRoundTrip();
  void fileTransferOfferRoundTrip();
  void fileTransferChunkRoundTrip();
  void fileTransferControlRoundTrip();
  void fileTransferRejectsInvalidOffers();
  void fileTransferRejectsInvalidChunks();
  void keepAliveRoundTrip();
  void keepAliveAckRoundTrip();
  void closeRoundTrip();
  void frameStartsWithDpp2Magic();
  void decodeRejectsTruncatedFrame();
  void decodeRejectsBadMagic();
  void decodeRejectsOversizedBody();
  void encodeRejectsOversizedPayload();
  void frameIsBigEndianWireOrder();
  void allMessageTypesRoundTrip();
};
