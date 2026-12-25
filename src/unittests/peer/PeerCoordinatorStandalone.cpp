/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerCoordinator.h"
#include "peer/PeerProtocol.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Intentionally independent of Qt, networking, platform input and DISPLAY.
// Build with only PeerProtocol.cpp, PeerCoordinator.cpp and this file.
namespace {

using namespace deskflow::peer;
using State = PeerCoordinator::State;
using Edge = PeerCoordinator::Edge;
using Bytes = std::vector<uint8_t>;

std::size_t assertions = 0;

void check(bool condition, const char *expression, int line)
{
  ++assertions;
  if (!condition)
    throw std::runtime_error("line " + std::to_string(line) + ": " + expression);
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

template<class Function> void rejects(Function function)
{
  bool rejected = false;
  try {
    function();
  } catch (const ProtocolError &) {
    rejected = true;
  }
  CHECK(rejected);
}

Message roundTrip(const Message &message)
{
  const auto bytes = PeerProtocol::encode(message);
  const auto decoded = PeerProtocol::decode(bytes.data(), bytes.size());
  CHECK(decoded.type == message.type);
  CHECK(decoded.payload == message.payload);
  return decoded;
}

void sameMessage(const Message &actual, const Message &expected)
{
  CHECK(actual.type == expected.type);
  CHECK(actual.payload == expected.payload);
}

constexpr uint32_t modifiers = 0x707f; // All existing Deskflow modifiers, including lock bits.
constexpr uint32_t semanticF1 = 0xefbe; // Deskflow kKeyF1, not a platform scancode.
constexpr uint16_t sourceButton = 0x0123;

Message key(MessageType type = MessageType::KeyDown, uint32_t id = semanticF1, uint16_t count = 1)
{
  return {type, PeerProtocol::keyPayload(id, modifiers, sourceButton, count, "de-DE")};
}

Message button(uint8_t id, bool down)
{
  return {MessageType::MouseButton, PeerProtocol::mouseButtonPayload(id, down ? 1 : 0)};
}

Message motion(uint16_t x, uint16_t y)
{
  return {MessageType::MouseMoveAbs, PeerProtocol::mouseMoveAbsPayload(x, y)};
}

struct Begin {
  int x;
  int y;
  uint32_t modifiers;
};

struct Endpoint {
  std::string name;
  Edge edge;
  int width;
  int height;
  PeerCoordinator coordinator;
  bool allowCapture = true;
  bool allowReceiving = true;
  bool captured = false;
  bool receiving = false;
  int captureCalls = 0;
  int releaseCalls = 0;
  int beginCalls = 0;
  int endCalls = 0;
  std::size_t releasedKeys = 0;
  std::size_t releasedButtons = 0;
  uint32_t heldModifiers = 0;
  std::set<uint16_t> heldKeys;
  std::set<uint8_t> heldButtons;
  std::vector<std::pair<int, int>> releasePositions;
  std::vector<Begin> beginnings;
  std::vector<Message> injected;
  std::vector<State> states;

  Endpoint(std::string peerName, Edge peerEdge, int w, int h)
      : name(std::move(peerName)), edge(peerEdge), width(w), height(h), coordinator(name, edge, w, h)
  {
    coordinator.capture = [this] {
      CHECK(!captured);
      CHECK(!receiving);
      ++captureCalls;
      captured = allowCapture;
      return allowCapture;
    };
    coordinator.release = [this](int x, int y) {
      CHECK(captured);
      CHECK(!receiving);
      CHECK(x >= 0 && x < width);
      CHECK(y >= 0 && y < height);
      captured = false;
      ++releaseCalls;
      releasePositions.emplace_back(x, y);
    };
    coordinator.beginReceiving = [this](int x, int y, uint32_t mask) {
      CHECK(!captured);
      CHECK(!receiving);
      CHECK(x >= 0 && x < width);
      CHECK(y >= 0 && y < height);
      ++beginCalls;
      if (!allowReceiving)
        return false;
      receiving = true;
      heldModifiers = mask;
      beginnings.push_back({x, y, mask});
      return true;
    };
    coordinator.endReceiving = [this] {
      CHECK(receiving);
      CHECK(!captured);
      receiving = false;
      ++endCalls;
      releasedKeys += heldKeys.size();
      releasedButtons += heldButtons.size();
      heldKeys.clear();
      heldButtons.clear();
      heldModifiers = 0;
    };
    coordinator.inject = [this](const Message &message) {
      CHECK(receiving);
      CHECK(!captured);
      switch (message.type) {
      case MessageType::KeyDown:
      case MessageType::KeyUp:
      case MessageType::KeyRepeat: {
        const auto info = PeerProtocol::parseKey(message.payload);
        heldModifiers = info.modifiers;
        if (message.type == MessageType::KeyDown)
          heldKeys.insert(info.button);
        else if (message.type == MessageType::KeyUp)
          heldKeys.erase(info.button);
        break;
      }
      case MessageType::MouseButton: {
        const auto info = PeerProtocol::parseMouseButton(message.payload);
        if (info.pressed)
          heldButtons.insert(info.button);
        else
          heldButtons.erase(info.button);
        break;
      }
      case MessageType::MouseMoveAbs: {
        const auto info = PeerProtocol::parseMouseMoveAbs(message.payload);
        CHECK(info.x < width);
        CHECK(info.y < height);
        break;
      }
      case MessageType::MouseMoveRel:
        (void)PeerProtocol::parseMouseMoveRel(message.payload);
        break;
      case MessageType::MouseWheel:
        (void)PeerProtocol::parseMouseWheel(message.payload);
        break;
      default:
        CHECK(false);
      }
      injected.push_back(message);
    };
    coordinator.stateChanged = [this](State state) { states.push_back(state); };
  }
};

struct Packet {
  int from;
  Bytes bytes;
};

struct Pair {
  Endpoint a;
  Endpoint b;
  std::deque<Packet> wire;

  Pair(Edge aEdge = Edge::Right, Edge bEdge = Edge::Left,
       int aw = 101, int ah = 81, int bw = 201, int bh = 161,
       std::string aName = "alpha", std::string bName = "beta")
      : a(std::move(aName), aEdge, aw, ah), b(std::move(bName), bEdge, bw, bh)
  {
    a.coordinator.send = [this](const Message &message) { enqueue(0, message); };
    b.coordinator.send = [this](const Message &message) { enqueue(1, message); };
    for (int from : {0, 1}) {
      const auto &source = endpoint(from);
      const auto hello = roundTrip({MessageType::Hello,
          PeerProtocol::helloPayload(source.name, source.width, source.height, 0)});
      endpoint(1 - from).coordinator.connect(PeerProtocol::parseHello(hello.payload));
    }
  }

  Endpoint &endpoint(int index) { return index == 0 ? a : b; }

  void enqueue(int from, const Message &message)
  {
    // Never call receive() inline: capture and ACK must remain asynchronous.
    wire.push_back({from, PeerProtocol::encode(message)});
  }

  Message peek(std::size_t index = 0) const
  {
    const auto &packet = wire.at(index);
    return PeerProtocol::decode(packet.bytes.data(), packet.bytes.size());
  }

  Message deliver(std::size_t index = 0)
  {
    CHECK(index < wire.size());
    auto packet = std::move(wire[index]);
    wire.erase(wire.begin() + static_cast<std::ptrdiff_t>(index));
    const auto message = PeerProtocol::decode(packet.bytes.data(), packet.bytes.size());
    endpoint(1 - packet.from).coordinator.receive(message);
    return message;
  }

  Message deliverFrom(int from)
  {
    const auto found = std::find_if(wire.begin(), wire.end(),
                                    [from](const Packet &packet) { return packet.from == from; });
    CHECK(found != wire.end());
    return deliver(static_cast<std::size_t>(found - wire.begin()));
  }

  void drain()
  {
    std::size_t deliveries = 0;
    while (!wire.empty()) {
      CHECK(++deliveries < 2048); // Bound an accidental input/ACK feedback loop.
      deliver();
    }
  }

  uint32_t establish(int from, int x, int y, uint32_t mask = modifiers)
  {
    auto &source = endpoint(from);
    auto &destination = endpoint(1 - from);
    source.coordinator.localMotion(x, y, mask);
    CHECK(source.coordinator.state() == State::Pending);
    CHECK(source.captured);
    CHECK(destination.coordinator.state() == State::Local);
    CHECK(wire.size() == 1);
    const auto token = source.coordinator.control();
    CHECK(token != 0);
    CHECK((token & 1u) == (source.name < destination.name ? 0u : 1u));
    CHECK(deliverFrom(from).type == MessageType::ScreenEnter);
    CHECK(destination.coordinator.state() == State::Receiving);
    CHECK(source.coordinator.state() == State::Pending);
    CHECK(destination.injected.empty());
    CHECK(deliverFrom(1 - from).type == MessageType::ScreenEnterAck);
    CHECK(source.coordinator.state() == State::Sending);
    CHECK(destination.coordinator.control() == token);
    CHECK(wire.empty());
    return token;
  }

  void idle()
  {
    for (auto *end : {&a, &b}) {
      CHECK(end->coordinator.state() == State::Local);
      CHECK(end->coordinator.control() == 0);
      CHECK(!end->captured);
      CHECK(!end->receiving);
      CHECK(end->heldKeys.empty());
      CHECK(end->heldButtons.empty());
      CHECK(end->heldModifiers == 0);
    }
    CHECK(wire.empty());
  }
};

void exactProtocolFields()
{
  const Bytes expected = {0, 0, 0xef, 0xbe, 0, 0, 0x70, 0x7f,
                          0x01, 0x23, 0, 7, 0, 0, 0, 5, 'd', 'e', '-', 'D', 'E'};
  CHECK(PeerProtocol::keyPayload(semanticF1, modifiers, sourceButton, 7, "de-DE") == expected);
  for (const auto type : {MessageType::KeyDown, MessageType::KeyUp, MessageType::KeyRepeat}) {
    const auto decoded = roundTrip({type, PeerProtocol::inputPayload(0x12345678, expected)});
    const auto tagged = PeerProtocol::parseInput(decoded.payload);
    CHECK(tagged.control == 0x12345678);
    CHECK(tagged.payload == expected);
    const auto info = PeerProtocol::parseKey(tagged.payload);
    CHECK(info.key == semanticF1);
    CHECK(info.modifiers == modifiers);
    CHECK(info.button == sourceButton);
    CHECK(info.count == 7);
    CHECK(info.language == "de-DE");
  }
  const auto frame = PeerProtocol::encode({MessageType::KeyRepeat, expected});
  const Bytes header = {'D', 'P', 'P', '3', 0, 0, 0, 22, 0x22};
  CHECK(Bytes(frame.begin(), frame.begin() + 9) == header);
  CHECK(Bytes(frame.begin() + 9, frame.end()) == expected);

  for (uint32_t id : {0u, 0xe0afu, semanticF1, 0x1f642u, 0x10ffffu, 0xffffffffu}) {
    const auto info = PeerProtocol::parseKey(roundTrip(
        {MessageType::KeyDown, PeerProtocol::keyPayload(id, 0x89ab707f, 65535, 1000, std::string(64, 'x'))}).payload);
    CHECK(info.key == id);
    CHECK(info.modifiers == 0x89ab707f);
    CHECK(info.button == 65535);
    CHECK(info.count == 1000);
    CHECK(info.language == std::string(64, 'x'));
  }
  const auto defaults = PeerProtocol::parseKey(PeerProtocol::keyPayload(semanticF1, 0));
  CHECK(defaults.button == 1);
  CHECK(defaults.count == 1);
  CHECK(defaults.language.empty());

  const auto enter = roundTrip({MessageType::ScreenEnter,
      PeerProtocol::screenEnterPayload(0x89abcdef, 65535, 0, modifiers)});
  CHECK(enter.payload == Bytes({0x89, 0xab, 0xcd, 0xef, 0xff, 0xff, 0, 0, 0, 0, 0x70, 0x7f}));
  const auto info = PeerProtocol::parseScreenEnter(enter.payload);
  CHECK(info.control == 0x89abcdef);
  CHECK(info.x == 65535);
  CHECK(info.y == 0);
  CHECK(info.modifiers == modifiers);
  for (bool accepted : {false, true}) {
    const auto ack = PeerProtocol::parseScreenEnterAck(roundTrip({MessageType::ScreenEnterAck,
        PeerProtocol::screenEnterAckPayload(0xfedcba98, accepted)}).payload);
    CHECK(ack.control == 0xfedcba98);
    CHECK(ack.accepted == accepted);
  }
  CHECK(PeerProtocol::parseScreenLeave(roundTrip({MessageType::ScreenLeave,
      PeerProtocol::screenLeavePayload(0xffffffff)}).payload) == 0xffffffff);

  const auto absolute = PeerProtocol::parseMouseMoveAbs(roundTrip(motion(0, 65535)).payload);
  CHECK(absolute.x == 0);
  CHECK(absolute.y == 65535);
  const auto relative = PeerProtocol::parseMouseMoveRel(roundTrip({MessageType::MouseMoveRel,
      PeerProtocol::mouseMoveRelPayload(-32768, 32767)}).payload);
  CHECK(relative.dx == -32768);
  CHECK(relative.dy == 32767);
  const auto wheel = PeerProtocol::parseMouseWheel(roundTrip({MessageType::MouseWheel,
      PeerProtocol::mouseWheelPayload(32767, -32768)}).payload);
  CHECK(wheel.dx == 32767);
  CHECK(wheel.dy == -32768);
  const auto mouseButton = PeerProtocol::parseMouseButton(roundTrip(button(255, true)).payload);
  CHECK(mouseButton.button == 255);
  CHECK(mouseButton.pressed == 1);
}

template<class Parser> void rejectCutsAndTrailing(const Bytes &valid, Parser parser)
{
  for (std::size_t length = 0; length < valid.size(); ++length) {
    const Bytes cut(valid.begin(), valid.begin() + static_cast<std::ptrdiff_t>(length));
    rejects([&] { (void)parser(cut); });
  }
  auto trailing = valid;
  trailing.push_back(0);
  rejects([&] { (void)parser(trailing); });
}

void malformedPayloads()
{
  rejectCutsAndTrailing(PeerProtocol::mouseMoveAbsPayload(1, 2), PeerProtocol::parseMouseMoveAbs);
  rejectCutsAndTrailing(PeerProtocol::mouseMoveRelPayload(-1, 2), PeerProtocol::parseMouseMoveRel);
  rejectCutsAndTrailing(PeerProtocol::mouseButtonPayload(1, 1), PeerProtocol::parseMouseButton);
  rejectCutsAndTrailing(PeerProtocol::mouseWheelPayload(-1, 2), PeerProtocol::parseMouseWheel);
  rejectCutsAndTrailing(PeerProtocol::screenEnterPayload(2, 1, 2, modifiers), PeerProtocol::parseScreenEnter);
  rejectCutsAndTrailing(PeerProtocol::screenEnterAckPayload(2, true), PeerProtocol::parseScreenEnterAck);
  rejectCutsAndTrailing(PeerProtocol::screenLeavePayload(2), PeerProtocol::parseScreenLeave);
  rejectCutsAndTrailing(key().payload, PeerProtocol::parseKey);
  auto badAck = PeerProtocol::screenEnterAckPayload(2, true);
  badAck[4] = 2;
  rejects([&] { (void)PeerProtocol::parseScreenEnterAck(badAck); });
  for (const auto &[source, count] : std::vector<std::pair<uint16_t, uint16_t>>{{0, 1}, {1, 0}, {1, 1001}, {1, 65535}}) {
    const auto payload = PeerProtocol::keyPayload(semanticF1, modifiers, source, count);
    rejects([&] { (void)PeerProtocol::parseKey(payload); });
  }
  rejects([] { (void)PeerProtocol::keyPayload(semanticF1, modifiers, 1, 1, std::string(65, 'x')); });
  auto languageTooLong = PeerProtocol::keyPayload(semanticF1, modifiers, 1, 1, std::string(64, 'x'));
  languageTooLong[15] = 65;
  languageTooLong.push_back('x');
  rejects([&] { (void)PeerProtocol::parseKey(languageTooLong); });
  auto badLanguageLength = key().payload;
  std::fill(badLanguageLength.begin() + 12, badLanguageLength.begin() + 16, 0xff);
  rejects([&] { (void)PeerProtocol::parseKey(badLanguageLength); });
  for (std::size_t length = 0; length < 4; ++length)
    rejects([&] { (void)PeerProtocol::parseInput(Bytes(length, 0)); });
  // The input envelope is intentionally opaque; the typed parser owns its body.
  const auto taggedEmpty = PeerProtocol::parseInput(PeerProtocol::inputPayload(2, {}));
  CHECK(taggedEmpty.control == 2);
  CHECK(taggedEmpty.payload.empty());
  rejects([&] { (void)PeerProtocol::parseKey(taggedEmpty.payload); });

  const std::string name = "peer-\xc3\xa9";
  const auto hello = roundTrip({MessageType::Hello, PeerProtocol::helloPayload(name, 8, 65535, 0)});
  const auto helloInfo = PeerProtocol::parseHello(hello.payload);
  CHECK(helloInfo.version == kProtocolVersion);
  CHECK(helloInfo.name == name);
  CHECK(helloInfo.screenW == 8);
  CHECK(helloInfo.screenH == 65535);
  rejectCutsAndTrailing(hello.payload, PeerProtocol::parseHello);
  auto badNameLength = hello.payload;
  std::fill(badNameLength.begin() + 1, badNameLength.begin() + 5, 0xff);
  rejects([&] { (void)PeerProtocol::parseHello(badNameLength); });
  const auto clipboard = PeerProtocol::clipboardDataPayload(1, 0xfedcba98, {0, 1, 0xff});
  rejectCutsAndTrailing(clipboard, PeerProtocol::parseClipboardData);
  auto badClipboardLength = clipboard;
  std::fill(badClipboardLength.begin() + 5, badClipboardLength.begin() + 9, 0xff);
  rejects([&] { (void)PeerProtocol::parseClipboardData(badClipboardLength); });
}

void frameBounds()
{
  const auto valid = PeerProtocol::encode(key());
  rejects([] { (void)PeerProtocol::decode(nullptr, 0); });
  rejects([] { (void)PeerProtocol::decode(nullptr, 9); });
  for (std::size_t length = 0; length < valid.size(); ++length)
    rejects([&] { (void)PeerProtocol::decode(valid.data(), length); });
  auto trailing = valid;
  trailing.push_back(0);
  rejects([&] { (void)PeerProtocol::decode(trailing.data(), trailing.size()); });
  auto concatenated = valid;
  concatenated.insert(concatenated.end(), valid.begin(), valid.end());
  rejects([&] { (void)PeerProtocol::decode(concatenated.data(), concatenated.size()); });
  auto oldMagic = valid;
  oldMagic[3] = '2';
  rejects([&] { (void)PeerProtocol::decode(oldMagic.data(), oldMagic.size()); });
  for (uint32_t bodyLength : {0u, 1u, static_cast<uint32_t>(kMaxPayloadSize + 2), 0xffffffffu}) {
    auto badLength = valid;
    for (int byte = 0; byte < 4; ++byte)
      badLength[4 + byte] = static_cast<uint8_t>(bodyLength >> (24 - 8 * byte));
    rejects([&] { (void)PeerProtocol::decode(badLength.data(), badLength.size()); });
  }
  const auto maximum = roundTrip({MessageType::ClipboardData, Bytes(kMaxPayloadSize, 0xa5)});
  CHECK(maximum.payload.size() == kMaxPayloadSize);
  rejects([] { (void)PeerProtocol::encode({MessageType::ClipboardData, Bytes(kMaxPayloadSize + 1, 0)}); });
  CHECK(roundTrip({MessageType::KeepAlive, {}}).payload.empty());
}

void directionalFlow(int from)
{
  Pair pair;
  auto &source = pair.endpoint(from);
  auto &destination = pair.endpoint(1 - from);
  const auto token = pair.establish(from, from == 0 ? 100 : 0, from == 0 ? 20 : 120);
  CHECK(destination.beginnings.size() == 1);
  CHECK(destination.beginnings[0].x == (from == 0 ? 1 : 99));
  CHECK(destination.beginnings[0].y == (from == 0 ? 40 : 60));
  CHECK(destination.beginnings[0].modifiers == modifiers);
  source.coordinator.relativeMotion(from == 0 ? 10 : -8, from == 0 ? 7 : -7);
  const std::vector<Message> input = {
      key(MessageType::KeyDown, 0x1f642), button(5, true), key(MessageType::KeyRepeat, 0x1f642, 17),
      key(MessageType::KeyUp, 0x1f642), button(5, false), key(), button(2, true),
      {MessageType::MouseWheel, PeerProtocol::mouseWheelPayload(-120, 240)}};
  for (const auto &message : input)
    source.coordinator.localInput(message);
  CHECK(destination.injected.empty());
  CHECK(pair.wire.size() == input.size() + 1);
  for (std::size_t i = 0; i < pair.wire.size(); ++i)
    CHECK(PeerProtocol::parseInput(pair.peek(i).payload).control == token);
  pair.drain();
  CHECK(destination.injected.size() == input.size() + 1);
  sameMessage(destination.injected[0], motion(from == 0 ? 11 : 91, from == 0 ? 47 : 53));
  for (std::size_t i = 0; i < input.size(); ++i)
    sameMessage(destination.injected[i + 1], input[i]);
  CHECK(destination.heldKeys.size() == 1);
  CHECK(destination.heldButtons.size() == 1);
  CHECK(source.releaseCalls == 0);

  source.coordinator.relativeMotion(from == 0 ? -12 : 10, 0);
  CHECK(source.coordinator.state() == State::Local);
  CHECK(source.releaseCalls == 1);
  CHECK(source.releasePositions[0].first == (from == 0 ? 97 : 3));
  CHECK(source.releasePositions[0].second == (from == 0 ? 23 : 106));
  CHECK(destination.coordinator.state() == State::Receiving);
  CHECK(pair.wire.size() == 1);
  CHECK(pair.peek().type == MessageType::ScreenLeave);
  CHECK(PeerProtocol::parseScreenLeave(pair.peek().payload) == token);
  pair.drain();
  CHECK(source.captureCalls == 1);
  CHECK(destination.endCalls == 1);
  CHECK(destination.releasedKeys == 1);
  CHECK(destination.releasedButtons == 1);
  CHECK(source.states == std::vector<State>({State::Local, State::Pending, State::Sending, State::Local}));
  CHECK(destination.states == std::vector<State>({State::Local, State::Receiving, State::Local}));
  pair.idle();
}

void allEdgesAndExtremeGeometry()
{
  struct Geometry {
    Edge edge;
    Edge opposite;
    int x, y, enterX, enterY, dx, dy, releaseX, releaseY;
  };
  const Geometry geometries[] = {
      {Edge::Left, Edge::Right, 0, 20, 199, 40, 2, 0, 3, 20},
      {Edge::Right, Edge::Left, 100, 20, 1, 40, -2, 0, 97, 20},
      {Edge::Top, Edge::Bottom, 25, 0, 50, 159, 0, 2, 25, 3},
      {Edge::Bottom, Edge::Top, 25, 80, 50, 1, 0, -2, 25, 77}};
  for (const auto &geometry : geometries) {
    Pair pair(geometry.edge, geometry.opposite);
    pair.establish(0, geometry.x, geometry.y);
    CHECK(pair.b.beginnings[0].x == geometry.enterX);
    CHECK(pair.b.beginnings[0].y == geometry.enterY);
    pair.a.coordinator.relativeMotion(geometry.dx, geometry.dy);
    CHECK(pair.a.releasePositions.size() == 1);
    CHECK(pair.a.releasePositions[0] == std::make_pair(geometry.releaseX, geometry.releaseY));
    pair.drain();
    pair.idle();
  }
  Pair extreme(Edge::Bottom, Edge::Top, 8, 8, 65535, 65535);
  extreme.establish(0, 7, 7);
  CHECK(extreme.b.beginnings[0].x == 65534);
  CHECK(extreme.b.beginnings[0].y == 1);
  extreme.a.coordinator.relativeMotion(std::numeric_limits<int>::max(), std::numeric_limits<int>::max());
  extreme.a.coordinator.relativeMotion(std::numeric_limits<int>::min(), 0);
  extreme.drain();
  CHECK(extreme.b.injected.size() == 2);
  sameMessage(extreme.b.injected[0], motion(65534, 65534));
  sameMessage(extreme.b.injected[1], motion(0, 65534));
  extreme.a.coordinator.relativeMotion(0, std::numeric_limits<int>::min());
  CHECK(extreme.a.releasePositions[0] == std::make_pair(0, 4));
  extreme.drain();
  extreme.idle();
}

void pendingInputOrder()
{
  Pair pair;
  pair.a.coordinator.localMotion(100, 20, modifiers);
  const auto token = pair.a.coordinator.control();
  pair.a.coordinator.relativeMotion(2, 3);
  pair.a.coordinator.relativeMotion(4, 5);
  pair.a.coordinator.localInput(key());
  pair.a.coordinator.relativeMotion(6, 7);
  pair.a.coordinator.localInput(button(3, true));
  pair.a.coordinator.relativeMotion(8, 9);
  pair.a.coordinator.relativeMotion(10, 11);
  pair.a.coordinator.localInput(key(MessageType::KeyRepeat, semanticF1, 9));
  const Message wheel{MessageType::MouseWheel, PeerProtocol::mouseWheelPayload(-5, 12)};
  pair.a.coordinator.localInput(wheel);
  pair.a.coordinator.localInput(key(MessageType::KeyUp));
  pair.a.coordinator.relativeMotion(-2, -3);
  pair.a.coordinator.localInput(button(3, false));
  const std::vector<Message> expected = {
      motion(7, 48), key(), motion(13, 55), button(3, true), motion(31, 75),
      key(MessageType::KeyRepeat, semanticF1, 9), wheel, key(MessageType::KeyUp), motion(29, 72), button(3, false)};
  CHECK(pair.a.coordinator.state() == State::Pending);
  CHECK(pair.wire.size() == 1);
  CHECK(pair.b.injected.empty());
  pair.deliverFrom(0);
  CHECK(pair.a.coordinator.state() == State::Pending);
  CHECK(pair.b.injected.empty());
  pair.deliverFrom(1);
  CHECK(pair.a.coordinator.state() == State::Sending);
  CHECK(pair.wire.size() == expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    const auto outgoing = pair.peek(i);
    const auto envelope = PeerProtocol::parseInput(outgoing.payload);
    CHECK(envelope.control == token);
    sameMessage({outgoing.type, envelope.payload}, expected[i]);
  }
  pair.drain();
  CHECK(pair.b.injected.size() == expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i)
    sameMessage(pair.b.injected[i], expected[i]);
  CHECK(pair.b.heldKeys.empty());
  CHECK(pair.b.heldButtons.empty());
  pair.a.coordinator.takeLocalControl();
  pair.drain();
  pair.idle();
}

void holdRemote(Pair &pair)
{
  pair.a.coordinator.localInput(key());
  pair.a.coordinator.localInput(button(2, true));
  pair.drain();
  CHECK(pair.b.heldKeys.size() == 1);
  CHECK(pair.b.heldButtons.size() == 1);
}

void directTakeover()
{
  for (int actor : {0, 1}) {
    Pair pair;
    const auto token = pair.establish(0, 100, 20);
    holdRemote(pair);
    pair.endpoint(actor).coordinator.takeLocalControl();
    CHECK(pair.endpoint(actor).coordinator.state() == State::Local);
    CHECK(pair.a.releaseCalls == (actor == 0 ? 1 : 0));
    CHECK(pair.b.endCalls == (actor == 1 ? 1 : 0));
    CHECK(pair.wire.size() == 1);
    CHECK(PeerProtocol::parseScreenLeave(pair.peek().payload) == token);
    pair.endpoint(actor).coordinator.takeLocalControl();
    CHECK(pair.wire.size() == 1);
    pair.drain();
    CHECK(pair.a.releaseCalls == 1);
    CHECK(pair.b.endCalls == 1);
    CHECK(pair.b.releasedKeys == 1);
    CHECK(pair.b.releasedButtons == 1);
    pair.enqueue(0, {MessageType::KeyDown, PeerProtocol::inputPayload(token, key().payload)});
    pair.enqueue(0, {MessageType::ScreenLeave, PeerProtocol::screenLeavePayload(token)});
    pair.enqueue(1, {MessageType::ScreenEnterAck, PeerProtocol::screenEnterAckPayload(token, true)});
    pair.enqueue(1, {MessageType::ScreenLeave, PeerProtocol::screenLeavePayload(token)});
    pair.drain();
    CHECK(pair.b.injected.size() == 2);
    CHECK(pair.a.releaseCalls == 1);
    CHECK(pair.b.endCalls == 1);
    pair.idle();
  }
}

void pendingCancellationAndReturn()
{
  for (bool entered : {false, true}) {
    for (bool returnAcrossEdge : {false, true}) {
      Pair pair;
      pair.a.coordinator.localMotion(100, 20, modifiers);
      pair.a.coordinator.localInput(key());
      if (entered)
        pair.deliverFrom(0); // ACK remains queued while the receiver is active.
      if (returnAcrossEdge)
        pair.a.coordinator.relativeMotion(-2, 0);
      else
        pair.a.coordinator.takeLocalControl();
      CHECK(pair.a.coordinator.state() == State::Local);
      CHECK(pair.a.releaseCalls == 1);
      pair.a.coordinator.takeLocalControl();
      pair.drain();
      CHECK(pair.b.injected.empty());
      CHECK(pair.b.beginCalls == 1);
      CHECK(pair.b.endCalls == 1);
      CHECK(pair.a.releaseCalls == 1);
      pair.idle();
    }
  }
}

void staleTransactions()
{
  Pair pair;
  const auto old = pair.establish(0, 100, 20);
  holdRemote(pair);
  pair.a.coordinator.takeLocalControl();
  pair.drain();
  pair.a.coordinator.localMotion(50, 20, 0); // Re-arm away from the seam.
  pair.a.coordinator.localMotion(100, 20, modifiers);
  const auto current = pair.a.coordinator.control();
  CHECK(current > old);
  CHECK((current & 1u) == (old & 1u));
  for (uint32_t stale : {0u, old, current + 1}) {
    for (bool accepted : {false, true}) {
      pair.enqueue(1, {MessageType::ScreenEnterAck, PeerProtocol::screenEnterAckPayload(stale, accepted)});
      pair.deliverFrom(1);
      CHECK(pair.a.coordinator.state() == State::Pending);
      CHECK(pair.a.coordinator.control() == current);
      CHECK(pair.a.releaseCalls == 1);
    }
  }
  const auto originalEnter = pair.peek();
  pair.deliverFrom(0);
  pair.deliverFrom(1);
  CHECK(pair.a.coordinator.state() == State::Sending);
  CHECK(pair.b.coordinator.state() == State::Receiving);
  const auto injected = pair.b.injected.size();
  for (uint32_t stale : {0u, old, current + 1}) {
    for (auto type : {MessageType::MouseMoveAbs, MessageType::MouseMoveRel, MessageType::MouseButton,
                      MessageType::MouseWheel, MessageType::KeyDown, MessageType::KeyUp, MessageType::KeyRepeat}) {
      const auto payload = type == MessageType::MouseMoveAbs ? motion(1, 1).payload : key().payload;
      pair.enqueue(0, {type, PeerProtocol::inputPayload(stale, payload)});
    }
    pair.enqueue(0, {MessageType::ScreenLeave, PeerProtocol::screenLeavePayload(stale)});
    pair.enqueue(1, {MessageType::ScreenLeave, PeerProtocol::screenLeavePayload(stale)});
    pair.enqueue(1, {MessageType::ScreenEnterAck, PeerProtocol::screenEnterAckPayload(stale, false)});
  }
  pair.drain();
  CHECK(pair.b.injected.size() == injected);
  CHECK(pair.a.coordinator.state() == State::Sending);
  CHECK(pair.b.coordinator.control() == current);
  CHECK(pair.a.releaseCalls == 1);
  CHECK(pair.b.endCalls == 1);
  pair.enqueue(0, originalEnter);
  pair.deliverFrom(0);
  CHECK(PeerProtocol::parseScreenEnterAck(pair.peek().payload).accepted);
  pair.drain();
  CHECK(pair.b.beginCalls == 2); // Duplicate active enter does not begin twice.
  pair.a.coordinator.localInput(key());
  pair.drain();
  CHECK(pair.b.injected.size() == injected + 1);
  pair.a.coordinator.takeLocalControl();
  pair.drain();
  pair.enqueue(0, originalEnter); // Ended transaction must never reactivate input.
  pair.deliverFrom(0);
  CHECK(!PeerProtocol::parseScreenEnterAck(pair.peek().payload).accepted);
  pair.drain();
  pair.enqueue(0, {MessageType::ScreenEnter, PeerProtocol::screenEnterPayload(old, 1, 40, modifiers)});
  pair.deliverFrom(0);
  CHECK(!PeerProtocol::parseScreenEnterAck(pair.peek().payload).accepted);
  pair.drain();
  CHECK(pair.b.beginCalls == 2);
  CHECK(pair.b.endCalls == 2);
  CHECK(pair.a.releaseCalls == 2);
  pair.idle();
}

void simultaneousCrossing()
{
  for (bool swapNames : {false, true}) {
    for (int firstArrival : {0, 1}) {
      Pair pair(Edge::Right, Edge::Left, 101, 81, 201, 161,
                swapNames ? "zulu" : "alpha", swapNames ? "alpha" : "zulu");
      const int winner = swapNames ? 1 : 0;
      const int loser = 1 - winner;
      pair.a.coordinator.localMotion(100, 20, modifiers);
      pair.b.coordinator.localMotion(0, 100, modifiers);
      const auto winnerKey = key(MessageType::KeyDown, winner == 0 ? 0x41 : 0x42);
      const auto loserKey = key(MessageType::KeyDown, loser == 0 ? 0x41 : 0x42);
      pair.endpoint(winner).coordinator.localInput(winnerKey);
      pair.endpoint(loser).coordinator.localInput(loserKey);
      CHECK(pair.a.coordinator.state() == State::Pending);
      CHECK(pair.b.coordinator.state() == State::Pending);
      CHECK(pair.wire.size() == 2);
      const auto token = pair.endpoint(winner).coordinator.control();
      pair.deliverFrom(firstArrival);
      pair.deliverFrom(1 - firstArrival); // Preserve FIFO within each direction.
      pair.drain();
      auto &source = pair.endpoint(winner);
      auto &destination = pair.endpoint(loser);
      CHECK(source.coordinator.state() == State::Sending);
      CHECK(destination.coordinator.state() == State::Receiving);
      CHECK(source.coordinator.control() == token);
      CHECK(destination.coordinator.control() == token);
      CHECK(source.captureCalls == 1);
      CHECK(source.releaseCalls == 0);
      CHECK(source.beginCalls == 0);
      CHECK(source.injected.empty());
      CHECK(destination.captureCalls == 1);
      CHECK(destination.releaseCalls == 1);
      CHECK(destination.beginCalls == 1);
      CHECK(destination.injected.size() == 1);
      sameMessage(destination.injected[0], winnerKey);
      destination.coordinator.takeLocalControl();
      pair.drain();
      CHECK(source.releaseCalls == 1);
      CHECK(destination.releaseCalls == 1);
      CHECK(destination.endCalls == 1);
      CHECK(destination.releasedKeys == 1);
      pair.idle();
    }
  }
}

void disconnectCleanup()
{
  // Pending before enter, pending while ACK is queued, sending, and receiving.
  for (int phase = 0; phase < 4; ++phase) {
    Pair pair;
    if (phase < 2) {
      pair.a.coordinator.localMotion(100, 20, modifiers);
      pair.a.coordinator.localInput(key());
      if (phase == 1)
        pair.deliverFrom(0);
    } else {
      pair.establish(0, 100, 20);
      holdRemote(pair);
    }
    const int first = phase == 3 ? 1 : 0;
    pair.endpoint(first).coordinator.disconnect();
    pair.endpoint(first).coordinator.disconnect();
    pair.endpoint(1 - first).coordinator.disconnect();
    pair.endpoint(1 - first).coordinator.disconnect();
    pair.wire.clear(); // A disconnected transport drops both directions' queued bytes.
    CHECK(pair.a.releaseCalls == 1);
    CHECK(pair.b.endCalls == (phase == 0 ? 0 : 1));
    CHECK(pair.b.releasedKeys == (phase >= 2 ? 1u : 0u));
    CHECK(pair.b.releasedButtons == (phase >= 2 ? 1u : 0u));
    for (auto *end : {&pair.a, &pair.b}) {
      CHECK(end->coordinator.state() == State::Disconnected);
      CHECK(end->coordinator.control() == 0);
      CHECK(!end->captured);
      CHECK(!end->receiving);
      CHECK(end->heldModifiers == 0);
      CHECK(end->heldKeys.empty());
      CHECK(end->heldButtons.empty());
      end->coordinator.localMotion(0, 0, modifiers);
      end->coordinator.relativeMotion(1, 1);
      end->coordinator.localInput(key());
      end->coordinator.receive({MessageType::ScreenEnterAck, {}});
      end->coordinator.tick();
    }
    CHECK(pair.wire.empty());
    CHECK(pair.a.captureCalls == 1);
  }
}

void pendingLimitsAndTimeout()
{
  {
    Pair pair;
    pair.a.coordinator.localMotion(100, 20, modifiers);
    for (int i = 0; i < 600; ++i)
      pair.a.coordinator.relativeMotion(1, 0);
    CHECK(pair.a.coordinator.state() == State::Pending);
    CHECK(pair.a.releaseCalls == 0);
    pair.deliverFrom(0);
    pair.deliverFrom(1);
    CHECK(pair.wire.size() == 1); // Adjacent motion cannot exhaust the pending queue.
    pair.drain();
    CHECK(pair.b.injected.size() == 1);
    sameMessage(pair.b.injected[0], motion(200, 40));
    pair.a.coordinator.takeLocalControl();
    pair.drain();
    pair.idle();
  }
  {
    Pair pair;
    pair.a.coordinator.localMotion(100, 20, modifiers);
    for (int i = 0; i < 256; ++i)
      pair.a.coordinator.localInput(key());
    CHECK(pair.a.coordinator.state() == State::Pending);
    CHECK(pair.a.releaseCalls == 0);
    pair.a.coordinator.localInput(key(MessageType::KeyUp));
    CHECK(pair.a.coordinator.state() == State::Local);
    CHECK(pair.a.releaseCalls == 1);
    pair.drain();
    CHECK(pair.b.injected.empty());
    CHECK(pair.b.endCalls == 1);
    pair.idle();
  }
  {
    Pair pair;
    pair.a.coordinator.localMotion(100, 20, modifiers);
    pair.a.coordinator.localInput(key());
    pair.a.coordinator.tick();
    CHECK(pair.a.coordinator.state() == State::Pending);
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));
    pair.a.coordinator.tick();
    CHECK(pair.a.coordinator.state() == State::Local);
    CHECK(pair.a.releaseCalls == 1);
    pair.a.coordinator.tick();
    pair.drain();
    CHECK(pair.a.releaseCalls == 1);
    CHECK(pair.b.injected.empty());
    CHECK(pair.b.endCalls == 1);
    pair.idle();
  }
}

void captureDenialAndEdgeRearming()
{
  Pair pair;
  pair.a.allowCapture = false;
  pair.a.coordinator.localMotion(99, 20, modifiers);
  CHECK(pair.a.captureCalls == 0);
  pair.a.coordinator.localMotion(100, 20, modifiers);
  CHECK(pair.a.captureCalls == 1);
  CHECK(pair.a.coordinator.state() == State::Local);
  CHECK(pair.wire.empty());
  pair.a.allowCapture = true;
  pair.a.coordinator.localMotion(100, 20, modifiers);
  CHECK(pair.a.captureCalls == 1);
  pair.a.coordinator.localMotion(95, 20, modifiers);
  pair.a.coordinator.localMotion(100, 20, modifiers);
  CHECK(pair.a.captureCalls == 1); // Still in the six-pixel seam margin.
  pair.a.coordinator.localMotion(94, 20, modifiers);
  pair.a.coordinator.localMotion(100, 20, modifiers);
  CHECK(pair.a.captureCalls == 2);
  pair.b.allowReceiving = false;
  pair.drain();
  CHECK(pair.a.releaseCalls == 1);
  CHECK(pair.b.beginCalls == 1);
  CHECK(pair.b.endCalls == 0);
  pair.idle();
  pair.b.allowReceiving = true;
  pair.a.coordinator.localMotion(50, 20, 0);
  pair.establish(0, 100, 20);
  pair.a.coordinator.takeLocalControl();
  pair.drain();
  CHECK(pair.a.releaseCalls == 2);
  CHECK(pair.b.endCalls == 1);
  pair.idle();
}

void invalidDimensionsNamesAndControl()
{
  for (int invalid : {std::numeric_limits<int>::min(), 0, 7, 65536, std::numeric_limits<int>::max()}) {
    rejects([&] { PeerCoordinator coordinator("alpha", Edge::Right, invalid, 81); });
    rejects([&] { PeerCoordinator coordinator("alpha", Edge::Right, 101, invalid); });
  }
  // HELLO name content/version/capability policy belongs to PeerTransport.
  // Here the coordinator owns distinct names and usable screen dimensions.
  for (const auto &hello : std::vector<PeerProtocol::HelloInfo>{
           {kProtocolVersion, "alpha", 101, 81, 0}, {kProtocolVersion, "beta", 0, 81, 0},
           {kProtocolVersion, "beta", 7, 81, 0}, {kProtocolVersion, "beta", 101, 0, 0},
           {kProtocolVersion, "beta", 101, 7, 0}}) {
    PeerCoordinator coordinator("alpha", Edge::Right, 101, 81);
    rejects([&] { coordinator.connect(hello); });
    CHECK(coordinator.state() == State::Disconnected);
  }
  for (int destination : {0, 1}) {
    Pair pair;
    auto &target = pair.endpoint(destination);
    const auto validControl = destination == 0 ? 3u : 2u;
    const std::vector<Message> malformed = {
        {MessageType::ScreenEnter, PeerProtocol::screenEnterPayload(0, 1, 1, 0)},
        {MessageType::ScreenEnter, PeerProtocol::screenEnterPayload(validControl ^ 1u, 1, 1, 0)},
        {MessageType::ScreenEnter, PeerProtocol::screenEnterPayload(validControl, target.width, 1, 0)},
        {MessageType::ScreenEnter, PeerProtocol::screenEnterPayload(validControl, 1, target.height, 0)},
        {MessageType::ScreenEnter, {}}, {MessageType::ScreenEnterAck, {0, 0, 0, 2, 2}},
        {MessageType::ScreenLeave, {0, 0, 2}}, {MessageType::KeyDown, {0, 0, 2}},
        {MessageType::Hello, {}}, {static_cast<MessageType>(0x7e), {}}};
    for (const auto &message : malformed) {
      pair.enqueue(1 - destination, message);
      rejects([&] { pair.deliver(); });
      CHECK(target.coordinator.state() == State::Local);
      CHECK(target.coordinator.control() == 0);
      CHECK(target.beginCalls == 0);
      CHECK(target.injected.empty());
    }
    CHECK(pair.wire.empty());
  }
}

void inactiveLeaveDoesNotDisarm()
{
  Pair pair;
  pair.enqueue(1, {MessageType::ScreenLeave, PeerProtocol::screenLeavePayload(0)});
  pair.drain();
  CHECK(pair.a.coordinator.state() == State::Local);
  CHECK(pair.a.releaseCalls == 0);
  pair.a.coordinator.localMotion(100, 20, modifiers);
  CHECK(pair.a.coordinator.state() == State::Pending);
  pair.a.coordinator.takeLocalControl();
  pair.drain();
  pair.idle();
}

} // namespace

int main()
{
  struct Case {
    const char *name;
    void (*run)();
  };
  const Case cases[] = {
      {"protocol exact semantic key/control/mouse fields", exactProtocolFields},
      {"protocol malformed and truncated typed payloads", malformedPayloads},
      {"protocol strict frame lengths and bounds", frameBounds},
      {"A to B acknowledged input and return", [] { directionalFlow(0); }},
      {"B to A acknowledged input and return", [] { directionalFlow(1); }},
      {"all edges and unequal/extreme screen geometry", allEdgesAndExtremeGeometry},
      {"pending input order and adjacent motion coalescing", pendingInputOrder},
      {"direct sender/receiver takeover releases exactly once", directTakeover},
      {"pending cancellation and pending seam return", pendingCancellationAndReturn},
      {"stale input/ACK/leave and monotonic enter replay", staleTransactions},
      {"simultaneous crossing: both orders and name roles", simultaneousCrossing},
      {"disconnect cleanup in pending/sending/receiving", disconnectCleanup},
      {"pending queue limit, motion flood and ACK timeout", pendingLimitsAndTimeout},
      {"capture/receive refusal and edge rearming", captureDenialAndEdgeRearming},
      {"invalid dimensions, duplicate names and control requests", invalidDimensionsNamesAndControl},
      {"inactive zero-token leave cannot disarm edge", inactiveLeaveDoesNotDisarm}};
  std::size_t failures = 0;
  for (const auto &test : cases) {
    const auto before = assertions;
    try {
      test.run();
      std::cout << "PASS " << test.name << " (" << assertions - before << " assertions)\n";
    } catch (const std::exception &error) {
      ++failures;
      std::cerr << "FAIL " << test.name << ": " << error.what() << '\n';
    }
  }
  std::cout << std::size(cases) << " cases, " << assertions << " assertions, " << failures << " failed cases\n";
  return failures == 0 ? 0 : 1;
}
