# Deskflow Peer

> Share one keyboard, mouse, and clipboard between two computers — symmetric, encrypted, lightweight, and without Electron.

[中文 README](README.md) · [Peer mode guide](PEER_MODE.md) · [Acknowledgements and third-party notices](ACKNOWLEDGEMENTS.md)

![Deskflow Peer workspace](docs/assets/deskflow-peer-workbench.png)

<p align="center">
  <img src="docs/assets/peer-handoff.gif" alt="Animated screen-edge handoff diagram" width="760">
</p>

## Why this project exists

Deskflow Peer turns two computers into a software KVM. Each computer keeps its own display and applications, while one keyboard and mouse can move across the configured screen edge. Text, images, and files copied on either side can be pasted on the other side without sending them through a cloud service or a chat app.

The design is deliberately symmetric for Windows/Linux workflows: either side may temporarily control the other, and either side can immediately reclaim local control. The UI stays small and local: static HTML/CSS/JavaScript is embedded in the executable; Qt only provides the local control server and process lifecycle.

## Features

- **Bidirectional keyboard and mouse**: move across a screen edge, choose any of four layouts, pause/resume sharing, and reclaim the local machine with the emergency shortcut shown in the control panel.
- **Bidirectional clipboard**: UTF-8 text, HTML, PNG/system bitmaps, and ordinary local files.
- **Real file paste**: Windows uses CF_HDROP; X11 uses text/uri-list. Received files are SHA-256 verified and published as the native file clipboard so a file manager can paste them with Ctrl + V.
- **Authenticated pairing**: TLS transport with pinned SHA-256 fingerprints and explicit wrong-fingerprint feedback.
- **Lightweight control center**: browser UI with no Electron, no remote CDN, and no font downloads. It binds only to loopback and uses a random per-run control URL.
- **Privacy first**: activity history stores only type, direction, and time; it never stores clipboard text, image pixels, file names, or absolute paths.
- **Native packages**: Ubuntu/Debian .deb, Windows NSIS installer, and portable ZIP.

## Current status

| Scope | Status | Notes |
|---|---|---|
| Linux X11 ↔ Linux X11 | ✅ Verified | Bidirectional input, edge handoff, reconnect, text/PNG/file clipboard |
| Windows ↔ Linux clipboard | ✅ Verified | Real LAN text, pixel-checked bitmap, and content-checked files in both directions |
| Control center | ✅ Verified | Pairing, layout, settings, pause/resume, exit, and error states on two isolated X11 desktops |
| Physical Windows input handoff | ⚠️ Needs real-machine regression | Windows build and clipboard are verified; physical input still needs a Windows test machine |
| Linux Wayland | ⏳ Not supported yet | Peer input capture currently requires X11 |

## Clipboard limits

- Encoded text/HTML/image data is limited to about 64 MiB, minus the protocol envelope.
- A transfer may contain up to 256 files and 128 MiB total. Directories, symbolic links, and duplicate leaf names are rejected.
- Received files are copies; source files are never moved or deleted.
- Peer uses the private DPP3 protocol. It is not wire-compatible with regular Deskflow, Synergy, Barrier, or Input Leap; install Peer on both computers.

## Install

### Ubuntu / Debian

Download the .deb from Releases:

https://github.com/Dipper-Z/deskflow-peer/releases

~~~bash
sudo apt install ./deskflow-peer-*.deb
~~~

Open Deskflow Peer Control from the application menu, or run:

~~~bash
deskflow-peer-ui
~~~

### Windows

Run DeskflowPeer-win64-setup.exe and launch Deskflow Peer Control from the Start menu. For a no-install setup, extract deskflow-peer-portable-win64.zip and run deskflow-peer-ui.exe from the extracted directory.

The Windows installer adds only a Peer-specific firewall rule for TCP 24801; it does not replace regular Deskflow and does not create a service or startup entry.

## Quick pairing

1. Put both computers on the same network and stop regular Deskflow/Synergy/Barrier instances.
2. Open Device settings on both sides. Copy each local address and SHA-256 fingerprint and exchange the pairing information through a trusted channel.
3. Paste the peer address and fingerprint, verify both fingerprints, and connect. Screen edges must be opposite (for example, right on one side and left on the other).
4. Copy text, images, or files and paste them in the target application or file manager on the other computer.

See PEER_MODE.md for command-line initialization, firewall troubleshooting, X11 requirements, and the local control channel.

## Build from source

Linux (Ubuntu 24.04 example):

~~~bash
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-tools-dev \\
  libssl-dev libx11-dev libxtst-dev libxkbfile-dev libxkbcommon-dev \\
  libxkbregistry-dev libxinerama-dev libxrandr-dev xclip

cmake -S . -B build-peer -G Ninja -DCMAKE_BUILD_TYPE=Release \\
  -DBUILD_PEER_ONLY=ON -DBUILD_TESTS=OFF -DBUILD_INSTALLER=ON \\
  -DBUILD_X11_SUPPORT=ON
cmake --build build-peer --parallel
(cd build-peer && cpack -G DEB)
~~~

Windows 64-bit cross-build from Linux:

~~~bash
JOBS=4 BUILD_NSIS=1 ./scripts/build-windows.sh
~~~

The script produces the portable ZIP and NSIS installer under dist-peer/. See PEER_MODE.md for the toolchain requirements.

## Verification

~~~bash
node --check src/apps/deskflow-peer-ui/panel.js
git diff --check
python3 scripts/test-peer-x11.py --binary build-peer/bin/deskflow-peer \\
  --output-directory build-peer-tests
~~~

The isolated integration test creates temporary X11/Xephyr desktops and never captures the desktop currently in use. It covers mutual authentication, edge handoff, keyboard/mouse, text, PNG, files, opt-outs, pause/resume, and activity-history clearing.

## License and acknowledgements

This project is distributed under the GNU GPL v2.0 (see LICENSE). It is based on the open-source Deskflow codebase and keeps the upstream copyright and license notices. We are grateful to the Deskflow/Synergy community for the cross-platform input, clipboard, and secure-transport foundation this project builds on.

See ACKNOWLEDGEMENTS.md for third-party components, license references, and attribution for the Peer additions. Please read .github/CONTRIBUTING.md before submitting code. Report security issues privately as described in docs/Security.md.

## Contributing

Bug reports, test reports, documentation improvements, and code contributions are welcome. Include the operating system, display protocol (X11/Wayland), Peer version, screen-edge configuration, and a minimal reproduction. Never upload private keys, certificates, or clipboard contents.

---

**English:** current page · **中文:** README.md
