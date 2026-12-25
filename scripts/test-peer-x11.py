#!/usr/bin/env python3
"""Exercise peer capture and injection only inside disposable nested X servers."""

import argparse
import binascii
import os
from pathlib import Path
import re
import select
import shutil
import signal
import socket
import struct
import subprocess
import tempfile
import time
import urllib.parse
import urllib.request
import zlib


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--output-directory", type=Path, required=True)
    args = parser.parse_args()
    args.output_directory.mkdir(parents=True, exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix="x11-", dir=args.output_directory))
    print(f"Test artifacts: {run}", flush=True)
    children = []
    logs = []
    real_display = os.environ.get("DISPLAY")
    isolated_displays = set()
    env = os.environ.copy()
    env.pop("DISPLAY", None)
    env.pop("WAYLAND_DISPLAY", None)
    env.pop("SESSION_MANAGER", None)
    # An unset address would let toolkit clients autolaunch desktop services.
    env["DBUS_SESSION_BUS_ADDRESS"] = f"unix:path={run}/no-session-bus"
    env["QT_ACCESSIBILITY"] = "0"
    env["QT_QPA_PLATFORM"] = "xcb"
    for key, name in (("HOME", "home"), ("XDG_CONFIG_HOME", "config"),
                      ("XDG_STATE_HOME", "state"), ("XDG_RUNTIME_DIR", "runtime")):
        directory = run / name
        directory.mkdir(mode=0o700)
        env[key] = str(directory)

    def spawn(command, name, display=None, pass_fds=()):
        child_env = env.copy()
        if display:
            if display in ({":0", ":0.0", real_display} - {None}) and display not in isolated_displays:
                raise RuntimeError("refusing to use the real desktop display")
            child_env["DISPLAY"] = display
        log = open(run / f"{name}.log", "w", buffering=1)
        logs.append(log)
        process = subprocess.Popen(command, env=child_env, stdout=log, stderr=subprocess.STDOUT,
                                   pass_fds=tuple(pass_fds), start_new_session=True)
        children.append(process)
        return process

    def server(command, name, parent=None):
        reader, writer = os.pipe()
        try:
            process = spawn(command + ["-displayfd", str(writer), "-nolisten", "tcp", "-ac", "-noreset"],
                            name, parent, (writer,))
        finally:
            os.close(writer)
        try:
            if not select.select([reader], [], [], 10)[0]:
                raise RuntimeError(f"{name} did not start; see its log")
            number = os.read(reader, 64).decode().strip()
        finally:
            os.close(reader)
        if not number.isdigit() or process.poll() is not None:
            raise RuntimeError(f"{name} failed to start; see its log")
        display = f":{number}"
        isolated_displays.add(display)
        return display

    def command(display, *arguments):
        if display in ({":0", ":0.0", real_display} - {None}) and display not in isolated_displays:
            raise RuntimeError("refusing to use the real desktop display")
        command_env = dict(env, DISPLAY=display)
        return subprocess.check_output(arguments, env=command_env, text=True, stderr=subprocess.STDOUT,
                                       timeout=10).strip()

    def wait_for(predicate, description, timeout=8):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if predicate():
                return
            time.sleep(0.05)
        print({name: process.poll() for name, process in peers.items()}, flush=True)
        for name in peers:
            print(text(f"peer-{name}")[-1600:], flush=True)
        raise RuntimeError(f"timeout waiting for {description}")

    def text(name):
        return (run / f"{name}.log").read_text(errors="replace")

    def free_port():
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            return listener.getsockname()[1]

    def png_chunk(kind, payload):
        chunk = kind + payload
        return struct.pack(">I", len(payload)) + chunk + struct.pack(">I", binascii.crc32(chunk) & 0xffffffff)

    def test_png(variant=0):
        width, height = 1280, 720
        rows = []
        for y in range(height):
            left = bytes((30 + variant, 80 + (y % 120), 140, 255))
            right = bytes((220, 100 + (y % 100), 40 + variant, 255))
            rows.append(b"\0" + left * (width // 2) + right * (width // 2))
        header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
        return (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header) +
                png_chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + png_chunk(b"IEND", b""))

    def png_dimensions(data):
        if len(data) < 24 or not data.startswith(b"\x89PNG\r\n\x1a\n") or data[12:16] != b"IHDR":
            return None
        return struct.unpack(">II", data[16:24])

    def clipboard_png(name):
        command_env = dict(env, DISPLAY=displays[name])
        return subprocess.check_output(["xclip", "-out", "-selection", "clipboard",
                                        "-target", "image/png"], env=command_env, timeout=15)

    def set_png_clipboard(name, payload, label):
        path = run / f"{label}.png"
        path.write_bytes(payload)
        spawn(["xclip", "-selection", "clipboard", "-target", "image/png",
               "-in", str(path)], f"xclip-{label}", displays[name])
        time.sleep(0.1)
        targets = command(displays[name], "xclip", "-out", "-selection", "clipboard", "-target", "TARGETS")
        if "image/png" not in targets:
            raise RuntimeError(f"xclip could not own {name}'s PNG clipboard: {targets}")

    try:
        if shutil.which("xclip") is None:
            raise RuntimeError("xclip is required for file clipboard integration checks")
        # A parent per seat: holding a button in A must not grab B's test pointer.
        hosts = {name: server(["Xvfb", "-screen", "0", "900x700x24"], f"parent-{name}") for name in ("A", "B")}
        displays = {}
        windows = {}
        profiles = {}
        ports = {}
        for name in ("A", "B"):
            parent = hosts[name]
            title = f"DeskflowPeer-Isolated-{name}"
            displays[name] = server(["Xephyr", "-screen", "800x600", "-title", title], f"screen-{name}", parent)
            windows[name] = command(parent, "xdotool", "search", "--sync", "--onlyvisible", "--name", f"^{title}$").splitlines()[0]
            command(parent, "xdotool", "windowmove", windows[name], "10", "10")
            profiles[name] = run / f"profile-{name}"
            ports[name] = free_port()
            init_env = dict(env, QT_QPA_PLATFORM="offscreen")
            init = subprocess.run([str(args.binary), "peer", "--peer-init", "--peer-name", name,
                                   "--peer-state-dir", str(profiles[name])], env=init_env,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=20)
            (run / f"init-{name}.log").write_text(init.stdout)
            if init.returncode:
                raise RuntimeError(f"identity initialization failed for {name}: {init.stdout}")
            match = re.search(r"SHA256: ([0-9A-Fa-f:]+)", init.stdout)
            if not match:
                raise RuntimeError(f"missing fingerprint for {name}")
            profiles[f"pin-{name}"] = match.group(1)
            settings = profiles[name] / "deskflow-peer.conf"
            settings.write_text(settings.read_text().replace("level=Info", "level=Debug"))
            spawn(["stdbuf", "-oL", "xev", "-name", f"PeerProbe-{name}", "-geometry", "796x596+0+0",
                   "-event", "keyboard", "-event", "mouse"], f"probe-{name}", displays[name])
            probe = command(displays[name], "xdotool", "search", "--sync", "--onlyvisible", "--name", f"^PeerProbe-{name}$").splitlines()[0]
            command(displays[name], "xdotool", "windowfocus", probe)

        entry_text = "clipboard snapshot on screen entry: 中文 and 😀\n"
        entry_clipboard = run / "text-on-entry-a.txt"
        entry_clipboard.write_text(entry_text, encoding="utf-8")
        spawn(["xclip", "-selection", "clipboard", "-target", "UTF8_STRING",
               "-in", str(entry_clipboard)], "xclip-text-on-entry-a", displays["A"])
        time.sleep(0.1)

        def start_peer(name):
            other = "B" if name == "A" else "A"
            return spawn([str(args.binary), "peer", "--peer", f"127.0.0.1:{ports[other]}",
                          "--peer-listen", f"127.0.0.1:{ports[name]}", "--peer-name", name,
                          "--peer-edge", "right" if name == "A" else "left",
                          "--peer-state-dir", str(profiles[name]),
                          "--peer-fingerprint", profiles[f"pin-{other}"]], f"peer-{name}", displays[name])

        peers = {name: start_peer(name) for name in ("A", "B")}
        wait_for(lambda: all("authenticated peer" in text(f"peer-{name}") for name in ("A", "B")),
                 "mutually authenticated TLS session", 12)
        print("PASS: separate identities and mutually authenticated TLS connection", flush=True)

        def set_file_clipboard(name, payload, label):
            source = run / f"{label}.bin"
            source.write_bytes(payload)
            set_existing_file_clipboard(name, source, label)
            return source

        def set_existing_file_clipboard(name, source, label):
            uri_list = run / f"{label}.uri-list"
            uri_list.write_text(source.resolve().as_uri() + "\r\n")
            process = spawn(["xclip", "-verbose", "-selection", "clipboard", "-target",
                             "text/uri-list", "-in", str(uri_list)], f"xclip-{label}", displays[name])
            time.sleep(0.1)
            if process.poll() is not None:
                raise RuntimeError(f"xclip could not own {name}'s clipboard")
            targets = command(displays[name], "xclip", "-out", "-selection", "clipboard", "-target", "TARGETS")
            if "text/uri-list" not in targets:
                raise RuntimeError(f"xclip did not offer text/uri-list: {targets}")

        def set_text_clipboard(name, value, label):
            source = run / f"{label}.txt"
            source.write_text(value, encoding="utf-8")
            spawn(["xclip", "-selection", "clipboard", "-target", "UTF8_STRING",
                   "-in", str(source)], f"xclip-{label}", displays[name])

        def get_text_clipboard(name):
            return subprocess.check_output(["xclip", "-out", "-selection", "clipboard",
                                            "-target", "UTF8_STRING"],
                                           env=dict(env, DISPLAY=displays[name]), timeout=10)

        def get_file_clipboard_paths(name):
            raw = command(displays[name], "xclip", "-out", "-selection", "clipboard", "-target",
                          "text/uri-list")
            paths = []
            for uri in raw.splitlines():
                if uri.startswith("file://"):
                    parsed = urllib.parse.urlparse(uri)
                    paths.append(Path(urllib.request.url2pathname(parsed.path)))
            return paths

        def activate(name, x, y):
            command(hosts[name], "xdotool", "windowfocus", windows[name])
            command(hosts[name], "xdotool", "mousemove", "--window", windows[name], str(x), str(y))
            time.sleep(0.15)

        def move(name, dx, dy=0):
            activate(name, 400 + dx, 300 + dy)

        parent = hosts["A"]
        activate("A", 400, 300)
        command(parent, "xdotool", "keydown", "shift")
        activate("A", 799, 300)
        wait_for(lambda: "peer control: sending;" in text("peer-A") and "peer control: receiving;" in text("peer-B"),
                 "A-to-B edge crossing")
        wait_for(lambda: get_text_clipboard("B") == entry_text.encode("utf-8"),
                 "clipboard snapshot on A-to-B screen entry")
        print("PASS: clipboard present before connection syncs when A enters B", flush=True)
        print("PASS: A physical edge crossing captures A and enters B", flush=True)

        for source_name, target_name, label, value in (
            ("A", "B", "text-a-to-b", "A-to-B plain text: English, 中文, 😀\nsecond line"),
            ("B", "A", "text-b-to-a", "B-to-A plain text: Ελληνικά, 日本語, 🧪\nsecond line"),
        ):
            expected = value.encode("utf-8")
            set_text_clipboard(source_name, value, label)

            def text_arrived():
                try:
                    return get_text_clipboard(target_name) == expected
                except (OSError, subprocess.SubprocessError):
                    return False

            wait_for(text_arrived, f"{source_name}-to-{target_name} UTF-8 text clipboard", 12)
            print(f"PASS: {source_name}-to-{target_name} UTF-8 text clipboard preserves Unicode and newlines",
                  flush=True)

        for source_name, target_name, label, payload in (
            ("A", "B", "clipboard-a-to-b", b"source A\x00binary\xff bytes\n"),
            ("B", "A", "clipboard-b-to-a", b"source B\x00symmetric\x80 bytes\n"),
        ):
            source_file = set_file_clipboard(source_name, payload, label)
            received = []
            def file_arrived():
                try:
                    received[:] = get_file_clipboard_paths(target_name)
                    return len(received) == 1 and received[0] != source_file and received[0].is_file() and received[0].read_bytes() == payload
                except (OSError, subprocess.SubprocessError):
                    return False
            wait_for(file_arrived, f"{source_name}-to-{target_name} file clipboard", 15)
            print(f"PASS: {source_name}-to-{target_name} file clipboard copies verified bytes", flush=True)
            if source_name == "A":
                updated_payload = b"updated content at the same source path\x00\xfe"
                source_file.write_bytes(updated_payload)
                set_existing_file_clipboard(source_name, source_file, "clipboard-a-updated-same-path")
                def updated_file_arrived():
                    try:
                        updated_paths = get_file_clipboard_paths(target_name)
                        return len(updated_paths) == 1 and updated_paths[0].read_bytes() == updated_payload
                    except (OSError, subprocess.SubprocessError):
                        return False
                wait_for(updated_file_arrived, "updated file at the same source path", 15)
                print("PASS: recopied file content updates even when its source path is unchanged", flush=True)

        large_png = test_png()
        set_png_clipboard("A", large_png, "large-image-a")
        received_png = []
        def image_arrived_a_to_b():
            try:
                targets = command(displays["B"], "xclip", "-out", "-selection", "clipboard",
                                  "-target", "TARGETS")
                if "image/png" not in targets:
                    return False
                received_png[:] = [clipboard_png("B")]
                return png_dimensions(received_png[0]) == (1280, 720)
            except (OSError, subprocess.SubprocessError):
                return False
        wait_for(image_arrived_a_to_b, "large A-to-B PNG clipboard", 20)
        print("PASS: A-to-B PNG clipboard survives a multi-megabyte DIB transfer", flush=True)

        set_png_clipboard("B", test_png(1), "large-image-b")
        def image_arrived_b_to_a():
            try:
                targets = command(displays["A"], "xclip", "-out", "-selection", "clipboard",
                                  "-target", "TARGETS")
                if "image/png" not in targets:
                    return False
                received_png[:] = [clipboard_png("A")]
                return png_dimensions(received_png[0]) == (1280, 720)
            except (OSError, subprocess.SubprocessError):
                return False
        wait_for(image_arrived_b_to_a, "large B-to-A PNG clipboard", 20)
        print("PASS: B-to-A PNG clipboard survives a multi-megabyte DIB transfer", flush=True)

        move("A", 120)
        before = text("probe-B")
        command(parent, "xdotool", "key", "a")
        command(parent, "xdotool", "click", "1")
        wait_for(lambda: "keysym 0x41, A" in text("probe-B")[len(before):],
                 "modifier held across A-to-B handoff")
        wait_for(lambda: "ButtonPress event" in text("probe-B")[len(before):] and
                 "ButtonRelease event" in text("probe-B")[len(before):], "mouse click A-to-B")
        command(parent, "xdotool", "keyup", "shift")
        time.sleep(0.15)
        before = text("probe-B")
        command(parent, "xdotool", "key", "a")
        wait_for(lambda: "keysym 0x61, a" in text("probe-B")[len(before):],
                 "modifier release delivered after handoff")
        print("PASS: A-to-B semantic key, modifier release and mouse input delivered", flush=True)
        move("A", -300)
        wait_for(lambda: text("peer-A").rstrip().endswith("peer control: local") or
                 "peer control: local" in text("peer-A").split("peer control: sending;", 1)[-1],
                 "return crossing to A")
        print("PASS: return crossing releases A capture", flush=True)

        activate("B", 400, 300)
        activate("B", 0, 300)
        wait_for(lambda: "peer control: sending;" in text("peer-B"), "B-to-A edge crossing")
        print("PASS: B physical edge crossing captures B and enters A", flush=True)
        move("B", -120)
        before = text("probe-A")
        command(hosts["B"], "xdotool", "key", "b")
        wait_for(lambda: "keysym 0x62, b" in text("probe-A")[len(before):], "semantic key B-to-A")
        print("PASS: B-to-A semantic key delivered", flush=True)
        if "peer control: local" in text("peer-B").split("peer control: sending;", 1)[-1]:
            raise RuntimeError("B unexpectedly returned before the emergency chord")
        command(hosts["B"], "xdotool", "key", "ctrl+alt+shift+F12")
        wait_for(lambda: "peer control: local" in text("peer-B").split("peer control: sending;", 1)[-1],
                 "emergency local release")
        print("PASS: emergency hotkey restores local input", flush=True)
        def state(name):
            matches = re.findall(r"peer control: (\w+)", text(f"peer-{name}"))
            return matches[-1] if matches else None

        def enter_b():
            activate("A", 400, 300)
            activate("A", 799, 300)
            wait_for(lambda: state("A") == "sending" and state("B") == "receiving", "A-to-B handoff")
            move("A", 120)

        def hold_b():
            start = len(text("probe-B"))
            command(parent, "xdotool", "keydown", "d", "mousedown", "1")
            wait_for(lambda: "keysym 0x64, d" in text("probe-B")[start:] and
                     "ButtonPress event" in text("probe-B")[start:], "held remote key and button")
            return len(text("probe-B"))

        def released_b(start):
            events = text("probe-B")[start:]
            return "KeyRelease event" in events and "keysym 0x64, d" in events and "ButtonRelease event" in events

        enter_b()
        before = len(text("probe-B"))
        command(parent, "xdotool", "click", "4", "click", "7")
        wait_for(lambda: all(f"button {n}," in text("probe-B")[before:] for n in (4, 7)), "two wheel axes")
        print("PASS: vertical and horizontal wheel events", flush=True)
        start = hold_b()
        activate("B", 365, 280)
        wait_for(lambda: state("B") == "local" and state("A") == "local" and released_b(start),
                 "physical receiver takeover releases held input")
        command(parent, "xdotool", "keyup", "d", "mouseup", "1")
        print("PASS: receiver takeover releases remote key and mouse button", flush=True)

        enter_b()
        start = hold_b()
        # Only interrupt our own test instance, never a running desktop process.
        peers["A"].kill()
        peers["A"].wait(timeout=5)
        wait_for(lambda: state("B") == "disconnected" and released_b(start), "disconnect releases held input")
        command(parent, "xdotool", "keyup", "d", "mouseup", "1")
        peers["A"] = start_peer("A")
        wait_for(lambda: state("A") == "local" and state("B") == "local", "authenticated reconnection", 12)
        print("PASS: abrupt disconnect releases held input; pair reconnects", flush=True)
        enter_b()
        peers["B"].terminate()
        peers["B"].wait(timeout=5)
        wait_for(lambda: state("A") == "disconnected", "sender returns locally when receiver quits")
        before = len(text("probe-A"))
        command(parent, "xdotool", "key", "r")
        wait_for(lambda: "keysym 0x72, r" in text("probe-A")[before:], "sender's local keyboard restored")
        print("PASS: receiver exit returns keyboard to local desktop", flush=True)
        print("All isolated X11 integration checks passed.", flush=True)
    finally:
        for process in reversed(children):
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGTERM)
        for process in reversed(children):
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait(timeout=5)
        for log in logs:
            log.close()


if __name__ == "__main__":
    main()
