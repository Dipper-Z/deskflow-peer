#include "PeerControlServer.h"

#include <QCommandLineParser>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTextStream>

int main(int argc, char **argv)
{
  QGuiApplication app(argc, argv);
  QGuiApplication::setQuitOnLastWindowClosed(false);
  QCoreApplication::setApplicationName("Deskflow Peer");
  QCommandLineParser parser;
  parser.setApplicationDescription("Deskflow Peer local control panel");
  parser.addHelpOption();
  parser.addOption({"peer-state-dir", "Peer identity and settings directory.", "directory"});
  parser.addOption({"peer-listen", "Local Peer listen address.", "address", ":24801"});
  parser.addOption({"no-open", "Print the local panel URL instead of opening a browser."});
  parser.process(app);

  auto directory = parser.value("peer-state-dir");
  if (directory.isEmpty()) {
#if defined(Q_OS_WIN)
    directory = QDir(qEnvironmentVariable("APPDATA")).filePath("DeskflowPeer");
#else
    directory = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)).filePath("deskflow-peer");
#endif
  }
  PeerControlServer panel(QDir(directory).absolutePath(), parser.value("peer-listen"));
  QString error;
  if (!panel.start(&error)) {
    QTextStream(stderr) << error << Qt::endl;
    return 1;
  }
  if (parser.isSet("no-open") || !QDesktopServices::openUrl(panel.url()))
    QTextStream(stdout) << panel.url().toString() << Qt::endl;
  return panel.reopened() ? 0 : app.exec();
}
