/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2011 Nick Bolton
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ClipboardTests.h"

#include "deskflow/Clipboard.h"
#include "deskflow/ClipboardImageCodec.h"
#include "deskflow/ClipboardFileList.h"

#include <QBuffer>
#include <QColor>
#include <QImage>

void ClipboardTests::initTestCase()
{
  m_log.setFilter(LogLevel::Level::Verbose);
}

void ClipboardTests::basicFunction()
{
  Clipboard clipboard;

  std::string actual = clipboard.marshall();
  // seems to return "\0\0\0\0" but EXPECT_EQ can't assert this,
  // so instead, just assert that first char is '\0'.
  QCOMPARE((int)actual[0], 0);

  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());
  QCOMPARE(clipboard.getTime(), 0);

  clipboard.close();

  QVERIFY(clipboard.open(1));
  QCOMPARE(clipboard.getTime(), 0);
}

void ClipboardTests::basicText()
{
  using enum IClipboard::Format;

  Clipboard clipboard;
  QVERIFY(clipboard.open(0));
  QVERIFY(!clipboard.has(Text));
  QCOMPARE(clipboard.get(Text), "");

  clipboard.add(Text, kTestString1);
  QVERIFY(clipboard.has(Text));
  QCOMPARE(clipboard.get(Text), kTestString1);

  std::string actual = clipboard.marshall();
  // string contains other data, but 8th char should be kText.
  QCOMPARE(static_cast<char>(Text), actual.at(7));
  QCOMPARE((int)actual[11], kTestString1.length());

  // // marshall closes the clipboard
  QVERIFY(clipboard.open(0));
  QVERIFY(clipboard.empty());

  clipboard.add(Text, kTestString2);
  QCOMPARE(clipboard.get(Text), kTestString2);
  clipboard.close();
}

void ClipboardTests::longerText()
{
  std::string text;
  text.append("Deskflow is Free and Open Source Software that lets you ");
  text.append("easily share your mouse and keyboard between multiple ");
  text.append("computers, where each computer has it's own display. No ");
  text.append("special hardware is required, all you need is a local area ");
  text.append("network. Deskflow is supported on Windows, Mac OS X and Linux.");

  Clipboard clipboard;
  clipboard.open(0);
  clipboard.add(IClipboard::Format::Text, text);
  clipboard.close();

  std::string actual = clipboard.marshall();

  // 4 asserts here, but that's ok because we're really just asserting 1
  // thing. the 32-bit size value is split into 4 chars. if the size is 287
  // (31 more than the 8-bit max size), the last char "rolls over" to 31
  // (this is caused by a bit-wise & on 0xff and 8-bit truncation). each
  // char before the last stores a bit-shifted version of the number, each
  // 1 more power than the last, which is done by bit-shifting [0] by 24,
  // [1] by 16, [2] by 8 ([3] is not bit-shifted).
  qInfo() << QString::fromStdString(actual);
  QCOMPARE(actual[8], 0);   // 287 >> 24 = 287 / (256^3) = 0
  QCOMPARE(actual[9], 0);   // 287 >> 16 = 287 / (256^2) = 0
  QCOMPARE(actual[10], 1);  // 287 >> 8 = 287 / (256^1) = 1(.121)
  QCOMPARE(actual[11], 31); // 287 - 256 = 31
}

void ClipboardTests::htmlText()
{
  Clipboard clipboard;
  clipboard.open(0);
  clipboard.add(IClipboard::Format::HTML, kTestString1);
  clipboard.close();

  std::string actual = clipboard.marshall();

  // string contains other data, but 8th char should be kHTML.
  QCOMPARE(static_cast<int>(IClipboard::Format::HTML), static_cast<int>(actual.at(7)));
}

void ClipboardTests::dualText()
{
  Clipboard clipboard;
  clipboard.open(0);
  clipboard.add(IClipboard::Format::Text, kTestString1);
  clipboard.add(IClipboard::Format::HTML, kTestString2);
  clipboard.close();

  std::string actual = clipboard.marshall();

  // the number of formats is stored inside the first 4 chars.
  // the writeUInt32 function right-aligns numbers in 4 chars,
  // so if you right align 2, it will be "\0\0\0\2" in a string.
  // we assert that the char at the 4th index is 2 (the number of
  // formats that we've added).
  QCOMPARE((int)actual[3], 2);
}

void ClipboardTests::marshalText()
{
  Clipboard clipboard;
  clipboard.open(0);
  clipboard.add(IClipboard::Format::Text, kTestString1);
  clipboard.close();

  std::string actual = clipboard.marshall();
  // string contains other data, but should end in the string we added.
  QCOMPARE(actual.substr(12), kTestString1);
}

void ClipboardTests::unMarshalText()
{
  Clipboard clipboard;
  std::string data;
  data += (char)0;
  data += (char)0;
  data += (char)0;
  data += (char)0; // 0 formats added
  clipboard.unmarshall(data, 0);
  clipboard.open(0);

  QVERIFY(!clipboard.has(IClipboard::Format::Text));
  clipboard.close();
}

void ClipboardTests::unMarshalLongerText()
{
  Clipboard clipboard;

  std::string text;
  text.append("Deskflow is Free and Open Source Software that lets you ");
  text.append("easily share your mouse and keyboard between multiple ");
  text.append("computers, where each computer has it's own display. No ");
  text.append("special hardware is required, all you need is a local area ");
  text.append("network. Deskflow is supported on Windows, Mac OS X and Linux.");

  std::string data;
  data += (char)0;
  data += (char)0;
  data += (char)0;
  data += (char)1; // 1 format added
  data += (char)0;
  data += (char)0;
  data += (char)0;
  data += (char)IClipboard::Format::Text;
  data += (char)0;  // 287 >> 24 = 287 / (256^3) = 0
  data += (char)0;  // 287 >> 16 = 287 / (256^2) = 0
  data += (char)1;  // 287 >> 8 = 287 / (256^1) = 1(.121)
  data += (char)31; // 287 - 256 = 31
  data += text;

  clipboard.unmarshall(data, 0);
  clipboard.open(0);
  QCOMPARE(clipboard.get(IClipboard::Format::Text), text);
  clipboard.close();
}

void ClipboardTests::unMarshalTextAndHtml()
{
  Clipboard clipboard;
  std::string data;
  data += (char)0;
  data += (char)0;
  data += (char)0;
  data += (char)2; // 2 formats added
  data += (char)0;
  data += (char)0;
  data += (char)0;
  data += (char)IClipboard::Format::Text;
  data += (char)0;
  data += (char)0;
  data += (char)0;
  data += (char)14;
  data += kTestString1;
  data += (char)0;
  data += (char)0;
  data += (char)0;
  data += (char)IClipboard::Format::HTML;
  data += (char)0;
  data += (char)0;
  data += (char)0;
  data += (char)10;
  data += kTestString2;

  clipboard.unmarshall(data, 0);
  clipboard.open(0);
  QCOMPARE(clipboard.get(IClipboard::Format::Text), kTestString1);
  QCOMPARE(clipboard.get(IClipboard::Format::HTML), kTestString2);
  clipboard.close();
}

void ClipboardTests::roundTripAllFormats()
{
  const std::string bitmap({char(0), char(0xff), char(0x01), char(0x80)});
  Clipboard source;
  source.open(0);
  source.empty();
  source.add(IClipboard::Format::Text, "peer text");
  source.add(IClipboard::Format::HTML, "<b>peer html</b>");
  source.add(IClipboard::Format::Bitmap, bitmap);
  const auto files = ClipboardFileList::serialize({"/tmp/peer file.txt", "/tmp/第二个.txt"});
  source.add(IClipboard::Format::FileList, files);
  source.close();

  Clipboard destination;
  destination.unmarshall(source.marshall(), 0);
  QVERIFY(destination.open(0));
  QCOMPARE(destination.get(IClipboard::Format::Text), std::string("peer text"));
  QCOMPARE(destination.get(IClipboard::Format::HTML), std::string("<b>peer html</b>"));
  QCOMPARE(destination.get(IClipboard::Format::Bitmap), bitmap);
  QCOMPARE(destination.get(IClipboard::Format::FileList), files);
  destination.close();
}

void ClipboardTests::fileListCanonicalEncoding()
{
  const std::vector<std::string> paths{"/tmp/one.txt", "/tmp/two.txt"};
  const auto data = ClipboardFileList::serialize(paths);
  QVERIFY(ClipboardFileList::parse(data) == paths);
  QVERIFY(data.size() >= 2 && data[data.size() - 1] == '\0' && data[data.size() - 2] == '\0');
  QCOMPARE(ClipboardFileList::parse(std::string_view{}).size(), std::size_t(0));
}

void ClipboardTests::fileListUriListConversion()
{
  const std::string uriList = "# copied files\r\nfile:///tmp/a%20b.txt\r\nfile://localhost/tmp/%E4%B8%AD%E6%96%87.txt\r\nfile://other-host/tmp/ignored\r\nhttps://example.invalid/file\r\n";
  const auto fileList = ClipboardFileList::fromUriList(uriList);
  QVERIFY(ClipboardFileList::parse(fileList) == (std::vector<std::string>{"/tmp/a b.txt", "/tmp/中文.txt"}));
  QCOMPARE(ClipboardFileList::toUriList(fileList),
           std::string("file:///tmp/a%20b.txt\r\nfile:///tmp/%E4%B8%AD%E6%96%87.txt\r\n"));
}

void ClipboardTests::networkClipboardOmitsLocalFilePaths()
{
  Clipboard source;
  const auto files = ClipboardFileList::serialize({"/home/user/private.txt"});
  source.open(0);
  source.empty();
  source.add(IClipboard::Format::Text, "shared text");
  source.add(IClipboard::Format::FileList, files);
  source.close();

  const auto local = source.marshall();
  const auto network = IClipboard::marshallForNetwork(&source);
  QVERIFY(local.size() > network.size());

  Clipboard received;
  IClipboard::unmarshallNetwork(&received, local, 0);
  QVERIFY(received.open(0));
  QCOMPARE(received.get(IClipboard::Format::Text), std::string("shared text"));
  QVERIFY(!received.has(IClipboard::Format::FileList));
  received.close();
}

void ClipboardTests::networkClipboardUsesExpandedLimitWhenNegotiated()
{
  constexpr std::size_t expandedPayloadLimit = 16u * 1024u * 1024u;
  const std::string bitmap(2u * 1024u * 1024u, 'b');
  Clipboard source;
  source.open(0);
  source.empty();
  source.add(IClipboard::Format::Text, "image text");
  source.add(IClipboard::Format::Bitmap, bitmap);
  source.close();

  const auto legacy = IClipboard::marshallForNetwork(&source, 1024u * 1024u - 9u);
  QVERIFY(legacy.size() < 1024u * 1024u);
  Clipboard legacyReceived;
  IClipboard::unmarshallNetwork(&legacyReceived, legacy, 0);
  QVERIFY(legacyReceived.open(0));
  QCOMPARE(legacyReceived.get(IClipboard::Format::Text), std::string("image text"));
  QVERIFY(!legacyReceived.has(IClipboard::Format::Bitmap));
  legacyReceived.close();

  const auto expanded = IClipboard::marshallForNetwork(&source, expandedPayloadLimit);
  QVERIFY(expanded.size() > 1024u * 1024u);
  QVERIFY(expanded.size() < expandedPayloadLimit);
  Clipboard expandedReceived;
  IClipboard::unmarshallNetwork(&expandedReceived, expanded, 0);
  QVERIFY(expandedReceived.open(0));
  QCOMPARE(expandedReceived.get(IClipboard::Format::Text), std::string("image text"));
  QCOMPARE(expandedReceived.get(IClipboard::Format::Bitmap), bitmap);
  expandedReceived.close();
}

void ClipboardTests::clipboardPngCodecRoundTrip()
{
  QImage image(2, 2, QImage::Format_ARGB32);
  image.setPixelColor(0, 0, QColor(240, 20, 10, 255));
  image.setPixelColor(1, 0, QColor(10, 60, 220, 128));
  image.setPixelColor(0, 1, QColor(30, 180, 70, 64));
  image.setPixelColor(1, 1, QColor(90, 40, 130, 0));
  QByteArray sourcePng;
  QBuffer buffer(&sourcePng);
  QVERIFY(buffer.open(QIODevice::WriteOnly));
  QVERIFY(image.save(&buffer, "PNG"));

  const auto dib = deskflow::pngToBitmapDib(std::string(sourcePng.constData(), sourcePng.size()));
  QVERIFY(!dib.empty());
  const auto roundTripPng = deskflow::bitmapDibToPng(dib);
  QVERIFY(!roundTripPng.empty());
  QImage roundTrip;
  const auto roundTripBytes = QByteArray::fromRawData(roundTripPng.data(), static_cast<int>(roundTripPng.size()));
  QVERIFY(roundTrip.loadFromData(roundTripBytes, "PNG"));
  QCOMPARE(roundTrip.pixelColor(0, 0), QColor(240, 20, 10, 255));
  QCOMPARE(roundTrip.pixelColor(1, 0), QColor(10, 60, 220, 128));
  QCOMPARE(roundTrip.pixelColor(0, 1), QColor(30, 180, 70, 64));
  QCOMPARE(roundTrip.pixelColor(1, 1), QColor(90, 40, 130, 0));
}

void ClipboardTests::equalClipboards()
{
  Clipboard clipboard1;
  clipboard1.open(0);
  clipboard1.add(IClipboard::Format::Text, kTestString1);
  clipboard1.close();

  Clipboard clipboard2;
  Clipboard::copy(&clipboard2, &clipboard1);

  clipboard2.open(0);
  QCOMPARE(clipboard2.get(IClipboard::Format::Text), kTestString1);
  clipboard2.close();
}

QTEST_MAIN(ClipboardTests)
