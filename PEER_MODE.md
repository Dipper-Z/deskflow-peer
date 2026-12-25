# Deskflow Peer Mode (DPP3)

Deskflow Peer is a symmetric keyboard/mouse-sharing mode for Linux X11 and
Windows. Both computers capture and inject input, with only one side sending
at a time. It uses its own TLS-pinned protocol on TCP port 24801; it is not
wire-compatible with regular Deskflow, Synergy, Barrier, or Input Leap.

## Current status

- Linux X11 ↔ Linux X11 isolated integration passed on 2026-12-23. Coverage
  includes mutual TLS pinning, screen-edge handoff in both directions, key,
  mouse and wheel input, local takeover, the emergency hotkey, disconnect
  release and reconnection.
- Windows peer was cross-compiled and packaged on 2026-12-24. On 2026-12-25,
  the real Windows and Linux peers authenticated over the LAN and passed
  bidirectional clipboard checks for UTF-8 text, a pixel-verified bitmap and
  files with verified contents. Physical Windows keyboard/mouse handoff has
  not been verified yet.
- Deskflow Peer now includes a responsive browser-based control panel for
  X11/Linux and Windows. On 2026-12-25, its authenticated process channel was
  exercised on two disposable X11 desktops: screen-edge layout and handoff,
  mouse and keyboard enable/disable, local reclaim, bidirectional text, PNG
  and file paste, clipboard/file opt-out, activity-history clearing, pause,
  resume and clean exit. This isolated run does not verify physical input on
  Windows or how it looks in every operating system's browser.
- Clipboard transport preserves UTF-8 text, HTML and bitmap formats through
  Deskflow's existing clipboard codec. X11 supports native `image/png`; encoded
  data can reach 64 MiB minus the 9-byte clipboard envelope. DPP3 requires a
  matching protocol version and magic, so DPP2 peers must be upgraded before
  connecting. The isolated X11 integration verifies PNG clipboard transfer in
  both directions with a 3.7 MiB decoded bitmap. Windows Peer reports every
  external clipboard update, including the first update before it has owned
  the clipboard. Sync also sends a fresh snapshot when the sending peer enters
  the remote screen. This shares content copied before peers connect.
- File copy/paste is implemented as a separate DPP3 transfer capability.
  Windows uses native `CF_HDROP`; X11 reads/writes `text/uri-list` and watches
  selection-owner changes with XFixes. Only regular local files are accepted;
  directories, symbolic links and duplicate leaf names are rejected. Received
  items are always copies; source files are never moved or deleted. Offers carry
  leaf names, sizes and SHA-256 digests; bytes use 64 KiB chunks with a
  256-file/128 MiB selection limit and explicit receive acknowledgement.
  Received files are verified in a user-private cache and published as the
  receiving machine's native file clipboard, so paste works in its file
  manager. Normal clipboard frames never carry source absolute paths. The
  isolated test verifies binary file contents in both directions; it does not
  validate every file manager's custom clipboard MIME extensions.

Linux support currently requires an X11 desktop. A regular Deskflow process
must not run at the same time as Deskflow Peer on either computer: both capture
system input, and running both can duplicate or steal input. Keep regular
Deskflow installed as a fallback; close it on both computers before testing
Peer. Press Ctrl + Alt + Shift + F12 on the sending computer to return control
locally.

## Pair the computers

Use distinct names and share only the printed SHA-256 fingerprints, never the
certificate files. Each computer must pin the other computer's fingerprint.

Initialize the Linux identity in an isolated profile:

~~~bash
./build-peer/bin/deskflow-peer peer --peer-init \
  --peer-name linux-peer \
  --peer-state-dir "$HOME/.config/deskflow-peer-dpp3"
~~~

On Windows, from PowerShell after installing the peer package:

~~~powershell
$peer = "$env:ProgramFiles\Deskflow Peer\deskflow-peer.exe"
& $peer peer --peer-init --peer-name windows-peer --peer-state-dir "$env:APPDATA\DeskflowPeer"
~~~

Exchange the two SHA256 lines, then run one command on each computer. The
following example uses documentation-only addresses from TEST-NET-1; replace
them with the actual addresses shown in the control panel. Windows is to the
right of Linux in this example:

Linux:

~~~bash
./build-peer/bin/deskflow-peer peer \
  --peer 192.0.2.20:24801 --peer-listen :24801 \
  --peer-name linux-peer --peer-edge right \
  --peer-state-dir "$HOME/.config/deskflow-peer-dpp3" \
  --peer-fingerprint <WINDOWS_SHA256>
~~~

Windows PowerShell:

~~~powershell
& $peer peer --peer 192.0.2.10:24801 --peer-listen :24801 --peer-name windows-peer --peer-edge left --peer-state-dir "$env:APPDATA\DeskflowPeer" --peer-fingerprint <LINUX_SHA256>
~~~

The peer process prints peer session ready after TLS and peer identity
validation. Cursor handoff follows the configured screen edges. If the
physical layout differs, change both peer-edge values to opposite sides.

The Windows installer adds a program-specific Windows Firewall rule for TCP
24801. If Linux has an inbound firewall enabled, allow TCP 24801 there too.
When Deskflow Peer Control is open, its workspace shows the live peer
connection. Connect, disconnect, directions, pause/resume and clipboard
settings are applied to the running Peer process. Commands use a private
per-user local socket; the HTTP panel binds only to localhost and uses a
random per-run URL. On failure, check its error message, both peer names,
port 24801, the confirmed fingerprint and input permissions.

## Browser control panel

Start the lightweight UI on Linux from the peer-only build:

~~~bash
./build-peer/bin/deskflow-peer-ui
~~~

It prepares the local identity and opens the default browser. The Debian
package also provides a “Deskflow Peer Control” application-menu entry. On
Windows, launch “Deskflow Peer Control” from the Start menu after installing
the peer-only package. The panel starts the input-capturing peer only when you
connect. Both machines still need to open the panel and pair with each other;
they should use opposite screen directions. Keep regular Deskflow stopped on
both machines while testing peer mode. Closing the browser tab leaves the
local controller running; choosing “退出控制中心” stops the peer session.

The panel uses static HTML, CSS and JavaScript embedded in its executable, so
it does not bundle Electron or download fonts, scripts or other web resources.
It shows clipboard content type and direction only, not clipboard text, image
pixels, file names or file paths. Its defaults use $HOME/.config/deskflow-peer
on Linux and %APPDATA%/DeskflowPeer on Windows.

## Build and test

Build the Linux X11 peer and run its isolated integration test:

~~~bash
cmake --build build-peer --parallel "$(nproc)"
./build-peer/bin/deskflow-peer-ui
python3 scripts/test-peer-x11.py \
  --binary build-peer/bin/deskflow-peer \
  --output-directory build-peer-tests
~~~

The test creates disposable Xvfb/Xephyr displays and refuses to use the real
desktop. It requires `xclip` for bidirectional file-clipboard checks and does
not validate physical Windows input capture/injection.

Build the current Windows executable, portable ZIP and installer from Linux:

~~~bash
BUILD_NSIS=1 JOBS=4 ./scripts/build-windows.sh
~~~

The default Windows installer is written to
dist-peer/DeskflowPeer-win64-setup.exe; the cross-build above writes its
installer to dist-peer/control/DeskflowPeer-win64-setup.exe. The peer-only
package does not uninstall or replace regular Deskflow. Start Deskflow Peer
Control from the installed Start-menu shortcut. The command-line peer remains
available for service integration and automated testing.
