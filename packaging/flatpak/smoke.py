#!/usr/bin/env python3
"""Run in a clean, non-root CI user session. No host signals or personal process output."""
import json
import os
from pathlib import Path
import re
import socket
import struct
import subprocess
import tarfile
import time

from build import APP, APP_ASSET, ARCH, DIST, READER_ASSET, WORK, check, output, run

PREVIEW = WORK / "evidence"
FP = ["flatpak", "--user"]
LAUNCH = FP + ["run", "--env=QT_QPA_PLATFORM=xcb", "--env=QT_QUICK_BACKEND=software",
               "--env=QT_SCALE_FACTOR=1", "--env=QT_FORCE_STDERR_LOGGING=1", APP]


def measure(page, source, expect_ok=True):
    cmd = LAUNCH + [f"--page={page}", "--interval=1", "--measure=5"]
    if source == "reader":
        cmd.append("--read-only-host")
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=40)
    log = result.stdout + result.stderr
    # Keep only aggregates, never raw per-process rows.
    metrics = [l for l in log.splitlines() if l.startswith(("source=", "live ", "traffic ", "cpu ", "memory "))]
    print(page, *metrics, sep="\n", flush=True)
    if not metrics:
        print(log[-1200:])
    check(f"source={source} readOnly=1 sandboxed=1" in log, "Scope or read-only policy mismatch")
    check((result.returncode == 0) == expect_ok, "Unexpected source result")
    m = re.search(r"avg_rows=([\d.]+)", log)
    check(bool(m), "No process counts")
    rows = float(m[1])
    if expect_ok:
        check("failed=0" in log and rows > 0, "No live rows")
        if page in ("cpu", "memory"):
            check(f"{page} valid=1" in log, "Missing live counters")
        if page == "network" or (page == "disk" and source == "reader"):
            check("validReadRate=1 validWriteRate=1" in log, "Device rate missing")
    else:
        check("failed=1" in log and rows == 0, "Reader loss must not fall back to local PIDs")
    return rows, metrics


def check_fallback():
    # Exercise the installed sandbox with Xvfb still available and a private
    # Wayland socket fixture. This checks mount policy, not compositor rendering.
    name = f"wayland-nkmonitor-{os.getpid()}"
    path = Path(os.environ["XDG_RUNTIME_DIR"]) / name
    with socket.socket(socket.AF_UNIX) as wayland:
        wayland.bind(str(path))
        try:
            subprocess.run([*FP, "run", "--command=sh", APP, "-ec",
                            'test -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY"; test -z "$DISPLAY"; '
                            'for p in /tmp/.X11-unix/X*; do test ! -S "$p"; done'],
                           env={**os.environ, "WAYLAND_DISPLAY": name}, check=True, timeout=30)
        finally:
            path.unlink()
    print("Wayland socket fixture mounted with no X11 socket or DISPLAY", flush=True)


def main():
    check(os.getuid() != 0, "Use an ordinary desktop user")
    check(APP not in output(*FP, "list", "--app", "--columns=application").splitlines(), "Use a clean CI installation")
    PREVIEW.mkdir(exist_ok=False)
    bundle = DIST / APP_ASSET
    expected = json.loads((DIST / "flatpak-release.json").read_text())["bundles"][ARCH]
    run(*FP, "install", "--noninteractive", "--assumeyes", "--bundle", bundle)
    check(output(*FP, "info", "--show-commit", APP) == expected["commit"], "Installed commit differs")
    check_fallback()
    facts = {"commit": expected["commit"], "x11_hidden_with_wayland_socket": True}
    namespace = output(*FP, "run", "--command=readlink", APP, "/proc/self/ns/pid")
    check(namespace != os.readlink("/proc/self/ns/pid"), "Sandbox PID namespace not isolated")
    run(*FP, "run", "--command=sh", APP, "-ec", "test -f /.flatpak-info; test ! -e /app/bin/nkmonitor-reader")
    path = Path(output(*FP, "run", "--command=sh", APP, "-c", 'printf "%s" "$XDG_DATA_HOME"'))
    real = Path.home() / ".var/app" / APP / "data"
    check(path in (real, Path("/var/data")), "Unexpected private data path")
    for theme, page, scene in (("light", "cpu", "main"), ("dark", "memory", "details"),
                               ("light", "disk", "quit"), ("dark", "cpu", "force"), ("dark", "network", "main")):
        name = f"{page}-{scene}-{theme}.png"
        run(*LAUNCH, "--demo", "--language=zh_CN", f"--theme={theme}", f"--page={page}",
            f"--scene={scene}", f"--screenshot={path/name}")
        png = (real / name).read_bytes()
        check(png.startswith(b"\x89PNG") and struct.unpack(">II", png[16:24]) == (1100, 720)
              and len(png)>15000, "Missing or invalid demo preview")
        (PREVIEW / name).write_bytes(png)
    counts = {}
    for page in ("cpu", "memory", "disk", "network"):
        counts[page], facts[f"sandbox_{page}"] = measure(page, "sandbox")
    _, facts["reader_absent"] = measure("cpu", "reader", False)
    # Exercise the helper shipped in the archive itself. This smoke test never
    # requests process management. It runs only on a fresh disposable CI VM.
    reader_dir = WORK / "test-reader"
    with tarfile.open(DIST / READER_ASSET) as tar:
        tar.extractall(reader_dir, filter="data")
    reader = reader_dir / "NkMonitor-reader/nkmonitor-reader"
    with subprocess.Popen([reader, "--serve", "--idle-exit=15"]) as child:
        for _ in range(40):
            check(child.poll() is None, "Reader stopped prematurely")
            socket = Path(os.environ["XDG_RUNTIME_DIR"]) / "app" / APP / "reader-v1.sock"
            if socket.is_socket():
                break
            time.sleep(.1)
        check(socket.is_socket(), "Reader did not bind")
        for page in ("cpu", "memory", "disk", "network"):
            rows, facts[f"reader_{page}"] = measure(page, "reader")
            if page in ("cpu", "memory", "disk"):
                check(rows > counts[page], "Reader did not expose a wider host process view")
        check(child.wait(timeout=25) == 0, "Reader did not stop cleanly")
    check(not socket.exists(), "Reader left the endpoint behind")
    _, facts["reader_stopped"] = measure("cpu", "reader", False)
    run(*FP, "uninstall", "--noninteractive", "--assumeyes", APP)
    check(APP not in output(*FP, "list", "--app", "--columns=application").splitlines(), "Failed to uninstall")
    (PREVIEW / "scope-checks.json").write_text(json.dumps(facts, indent=2) + "\n")


if __name__ == "__main__":
    main()
