#!/usr/bin/env python3
"""Apply all peer-mode + Qt6.4-compat patches to the freshly cloned tree.
Each patch is an exact-string replacement; any miss is reported as FAIL so
it can be fixed manually (upstream may have drifted between clones)."""
import sys, pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent

def patch(rel, old, new, must=True):
    p = ROOT / rel
    s = p.read_text()
    if old not in s:
        print(f"{'FAIL' if must else 'SKIP'} {rel}: pattern not found")
        return False
    p.write_text(s.replace(old, new, 1))
    print(f"OK   {rel}")
    return True

# 1. Root CMakeLists: Qt version + windeployqt cross-compile skip
patch("CMakeLists.txt",
      "set(REQUIRED_QT_VERSION 6.7.0)",
      "set(REQUIRED_QT_VERSION 6.4.0)")
patch("CMakeLists.txt",
      """if(DEPLOYQT STREQUAL "DEPLOYQT-NOTFOUND")
    message(FATAL_ERROR "Unable to locate the Qt Deploy Tool: \\"${DEPLOY_TOOL}\\"")
  endif()""",
      """if(DEPLOYQT STREQUAL "DEPLOYQT-NOTFOUND")
    # During cross-compile from Linux the windeployqt.exe binary cannot be
    # executed on the host; DLL bundling is handled by build-windows.sh.
    if(CMAKE_CROSSCOMPILING)
      message(STATUS "Skipping windeployqt during cross-compile")
      set(DEPLOYQT "${DEPLOY_TOOL}-not-found")
    else()
      message(FATAL_ERROR "Unable to locate the Qt Deploy Tool: \\"${DEPLOY_TOOL}\\"")
    endif()
  endif()""")

# 2. lib CMakeLists: add peer, disable gui
patch("src/lib/CMakeLists.txt",
      "add_subdirectory(net)\nadd_subdirectory(platform)",
      "add_subdirectory(net)\nadd_subdirectory(peer)\nadd_subdirectory(platform)")
patch("src/lib/CMakeLists.txt",
      "add_subdirectory(gui)",
      "# GUI disabled (Qt 6.7+ APIs; not needed for peer-mode v1)\n# add_subdirectory(gui)")

# 3. apps CMakeLists: disable gui
patch("src/apps/CMakeLists.txt",
      "add_subdirectory(deskflow-gui)",
      "# GUI disabled\n# add_subdirectory(deskflow-gui)")

# 4. unittests CMakeLists: add peer, disable gui
patch("src/unittests/CMakeLists.txt",
      "add_subdirectory(net)\nadd_subdirectory(platform)",
      "add_subdirectory(net)\nadd_subdirectory(peer)\nadd_subdirectory(platform)")
patch("src/unittests/CMakeLists.txt",
      "add_subdirectory(gui)",
      "# GUI disabled\n# add_subdirectory(gui)")

# 5. Libraries.cmake: guard MSVC flags on cross-compile
patch("cmake/Libraries.cmake",
      "elseif(WIN32)\n    set(CMAKE_CXX_FLAGS \"${CMAKE_CXX_FLAGS} /MP\")",
      "elseif(WIN32 AND NOT CMAKE_CROSSCOMPILING)\n    set(CMAKE_CXX_FLAGS \"${CMAKE_CXX_FLAGS} /MP\")")

# 6. platform CMakeLists: libei/libportal optional, WINAPI_LIBEI conditional
patch("src/lib/platform/CMakeLists.txt",
      """  pkg_check_modules(LIBEI REQUIRED QUIET "libei-1.0 >= ${REQUIRED_LIBEI_VERSION}")
  message(STATUS "libei version: ${LIBEI_VERSION}")

  pkg_check_modules(LIBPORTAL REQUIRED QUIET "libportal >= ${REQUIRED_LIBPORTAL_VERSION}")
  message(STATUS "libportal version: ${LIBPORTAL_VERSION}")""",
      """  pkg_check_modules(LIBEI QUIET "libei-1.0 >= ${REQUIRED_LIBEI_VERSION}")
  if(LIBEI_FOUND)
    message(STATUS "libei version: ${LIBEI_VERSION}")
  else()
    message(STATUS "libei not found (Wayland input capture disabled)")
  endif()

  pkg_check_modules(LIBPORTAL QUIET "libportal >= ${REQUIRED_LIBPORTAL_VERSION}")
  if(LIBPORTAL_FOUND)
    message(STATUS "libportal version: ${LIBPORTAL_VERSION}")
  else()
    message(STATUS "libportal not found (XDG portal integration disabled)")
  endif()""")
patch("src/lib/platform/CMakeLists.txt",
      "target_compile_definitions(platform PUBLIC WINAPI_LIBEI WINAPI_LIBPORTAL)",
      """target_compile_definitions(platform PUBLIC WINAPI_LIBPORTAL)
    if(LIBEI_FOUND)
      target_compile_definitions(platform PUBLIC WINAPI_LIBEI)
    endif()""")

# 7-8. Guard libei.h includes
patch("src/lib/platform/EiComputer.h",
      "#include <libei.h>",
      "#ifdef WINAPI_LIBEI\n#include <libei.h>\n#endif")
patch("src/lib/platform/EiEventQueueBuffer.h",
      "#include <libei.h>",
      "#ifdef WINAPI_LIBEI\n#include <libei.h>\n#endif")

# 9. Settings.cpp Qt 6.4 compat
patch("src/lib/common/Settings.cpp",
      "QStandardPaths::standardLocations(QStandardPaths::GenericStateLocation).at(0)",
      "QStandardPaths::standardLocations(QStandardPaths::AppDataLocation).at(0)")
patch("src/lib/common/Settings.cpp",
      "    cleanName.removeFirst();",
      "    cleanName.remove(0, 1);")
patch("src/lib/common/Settings.cpp",
      "    cleanName.removeLast();",
      "    cleanName.chop(1);")

# 10. LogLevel.h 3-arg indexOf
patch("src/lib/common/LogLevel.h",
      "    const auto index = m_levelOptions.indexOf(level, 0, Qt::CaseInsensitive);",
      """    int index = -1;
    for (int i = 0; i < m_levelOptions.size(); ++i) {
      if (m_levelOptions.at(i).compare(level, Qt::CaseInsensitive) == 0) {
        index = i;
        break;
      }
    }""")

# 11. SecureUtils.cpp removeLast -> chop
patch("src/lib/net/SecureUtils.cpp",
      "      formattedString.removeLast();",
      "      formattedString.chop(1);")
patch("src/lib/net/SecureUtils.cpp",
      "  formattedString.removeLast();",
      "  formattedString.chop(1);")

# 12. FingerprintDatabase.h missing include
patch("src/lib/net/FingerprintDatabase.h",
      "#include <QList>",
      "#include <QList>\n#include <QTextStream>")

# 13. Arch.h QtSystemDetection -> QtGlobal
patch("src/lib/arch/Arch.h",
      "#include <QtSystemDetection>",
      "#include <QtGlobal>")

# 14. XWindowsComputer fakeInputBegin/End FIXME
patch("src/lib/platform/XWindowsComputer.cpp",
      """void XWindowsComputer::fakeInputBegin()
{
  // FIXME -- not implemented
}

void XWindowsComputer::fakeInputEnd()
{
  // FIXME -- not implemented
}""",
      """void XWindowsComputer::fakeInputBegin()
{
  // Install an XTest grab so events we synthesize (XTestFake*) do not get
  // delivered back to us as if they were physical input. In peer mode this
  // is the suspend/resume primitive driven by PeerBridge.
  if (m_display != nullptr) {
    XTestGrabControl(m_display, True);
  }
}

void XWindowsComputer::fakeInputEnd()
{
  // Reverse the XTest grab installed by fakeInputBegin so local input is
  // captured again.
  if (m_display != nullptr) {
    XTestGrabControl(m_display, False);
  }
}""")

# 15. app CMakeLists: add PeerApp
patch("src/lib/deskflow/CMakeLists.txt",
      "  ServerApp.cpp\n  ServerApp.h",
      "  PeerApp.h\n  PeerApp.cpp\n  ServerApp.cpp\n  ServerApp.h")

# 16. CoreArgs.h peer options
patch("src/apps/deskflow-core/CoreArgs.h",
      """  inline static const auto options = {helpOption, versionOption, multiInstanceOption, configOption};""",
      """  // Peer mode options (DPP3)
  inline static const auto peerOption =
      QCommandLineOption("peer", "Peer mode: address of the peer (host:port)", "addr");
  inline static const auto peerNameOption =
      QCommandLineOption("peer-name", "Peer mode: this machine's peer name", "name");
  inline static const auto peerEdgeOption =
      QCommandLineOption("peer-edge", "Peer mode: edge the peer sits on: left/right/top/bottom (default right)", "edge",
                         "right");

  inline static const auto options = {helpOption, versionOption, multiInstanceOption, configOption,
                                       peerOption, peerNameOption, peerEdgeOption};""")

# 17. CoreArgParser.h peer accessors
patch("src/apps/deskflow-core/CoreArgParser.h",
      """  bool singleInstanceOnly() const;

private:""",
      """  bool singleInstanceOnly() const;
  bool peerMode() const;
  QString peerAddress() const;
  QString peerName() const;
  QString peerEdge() const;

private:""")
patch("src/apps/deskflow-core/CoreArgParser.h",
      """  bool m_singleInstance = true;
  static const QString s_headerText;""",
      """  bool m_peerMode = false;
  QString m_peerAddress;
  QString m_peerName;
  QString m_peerEdge = QStringLiteral("right");
  bool m_singleInstance = true;
  static const QString s_headerText;""")

# 18. CoreArgParser.cpp parse peer
patch("src/apps/deskflow-core/CoreArgParser.cpp",
      '"The mode to start in either: server or client"',
      '"The mode to start in either: server, client, or peer"')
patch("src/apps/deskflow-core/CoreArgParser.cpp",
      """  m_serverMode = (mode.compare("server", Qt::CaseInsensitive) == 0);
  m_clientMode = (mode.compare("client", Qt::CaseInsensitive) == 0);

  if ((!m_clientMode && !m_serverMode) || mode.isEmpty()) {
    showHelpText();
    exit(s_exitSuccess);
  }

  if (m_parser.isSet(CoreArgs::configOption)) {""",
      """  m_serverMode = (mode.compare("server", Qt::CaseInsensitive) == 0);
  m_clientMode = (mode.compare("client", Qt::CaseInsensitive) == 0);
  m_peerMode = (mode.compare("peer", Qt::CaseInsensitive) == 0);

  if ((!m_clientMode && !m_serverMode && !m_peerMode) || mode.isEmpty()) {
    showHelpText();
    exit(s_exitSuccess);
  }

  if (m_peerMode) {
    if (!m_parser.isSet(CoreArgs::peerOption)) {
      QTextStream(stderr) << "peer mode requires --peer <host:port>\\n";
      exit(s_exitSuccess);
    }
    m_peerAddress = m_parser.value(CoreArgs::peerOption);
    m_peerName = m_parser.isSet(CoreArgs::peerNameOption) ? m_parser.value(CoreArgs::peerNameOption) : QString();
    m_peerEdge = m_parser.value(CoreArgs::peerEdgeOption);
  }

  if (m_parser.isSet(CoreArgs::configOption)) {""")
patch("src/apps/deskflow-core/CoreArgParser.cpp",
      """bool CoreArgParser::singleInstanceOnly() const
{
  return m_singleInstance;
}""",
      """bool CoreArgParser::singleInstanceOnly() const
{
  return m_singleInstance;
}

bool CoreArgParser::peerMode() const
{
  return m_peerMode;
}

QString CoreArgParser::peerAddress() const
{
  return m_peerAddress;
}

QString CoreArgParser::peerName() const
{
  return m_peerName;
}

QString CoreArgParser::peerEdge() const
{
  return m_peerEdge;
}""")

# 19. deskflow-core.cpp PeerApp branch
patch("src/apps/deskflow-core/deskflow-core.cpp",
      '#include "deskflow/ClientApp.h"\n#include "deskflow/ServerApp.h"',
      '#include "deskflow/ClientApp.h"\n#include "deskflow/PeerApp.h"\n#include "deskflow/ServerApp.h"')
patch("src/apps/deskflow-core/deskflow-core.cpp",
      """  } else if (parser.clientMode()) {
    return new ClientApp(&events, processName);
  }
  return nullptr;""",
      """  } else if (parser.clientMode()) {
    return new ClientApp(&events, processName);
  } else if (parser.peerMode()) {
    return new PeerApp(&events, processName, parser.peerAddress(), parser.peerName(), parser.peerEdge());
  }
  return nullptr;""")

print("done")
