#!/usr/bin/env python3
"""Exercise an installed release in a clean, non-root session. Log aggregates only."""
from pathlib import Path
import argparse
import os
import platform
import re
import shutil
import struct
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("version")
parser.add_argument("--prefix", type=Path, default=Path("/usr"))
display = parser.add_mutually_exclusive_group()
display.add_argument("--x11", action="store_true")
display.add_argument("--wayland", action="store_true")
parser.add_argument("--market", action="store_true")
args = parser.parse_args()
app = args.prefix / ("bin/app" if args.market else "bin/nkmonitor")
app_id = "org.nextkde.NkMonitor"
share = args.prefix / "share"
if not __debug__ or os.getuid() == 0 or os.getuid() != os.geteuid():
    raise SystemExit("An ordinary unprivileged user and active assertions are required")
assert not (args.prefix / "bin/nkmonitor-reader").exists()
assert app.is_file() and not app.is_symlink() and not app.stat().st_mode & 0o6000
assert not os.access(app, os.W_OK) or args.prefix != Path("/usr")
with app.open("rb") as stream:
    header = stream.read(20)
assert header[:6] == b"\x7fELF\x02\x01" and struct.unpack_from("<H", header, 18)[0] == {
    "x86_64": 62, "aarch64": 183}[platform.machine()]
if args.market:
    assert args.prefix != Path("/usr") and (share / "icon.png").is_file()
    assert "Exec=kos-apps open --backend native-bundle --app " + app_id + "\n" in (args.prefix / "launch.desktop").read_text()
    licenses = args.prefix / "licenses"
else:
    assert "Exec=nkmonitor\n" in (share / f"applications/{app_id}.desktop").read_text()
    assert (share / f"icons/hicolor/scalable/apps/{app_id}.svg").is_file()
    assert (share / f"metainfo/{app_id}.metainfo.xml").is_file()
    licenses = share / "licenses/nkmonitor"
for name in ("LICENSE", "NOTICE.md", "Kos.Ui-LICENSE", "Kos.Ui-NOTICE.md", "LICENSE.Framework7", "provenance.json"):
    assert (licenses / name).stat().st_size > 0
if args.prefix == Path("/usr"):
    assert Path(shutil.which("nkmonitor")).resolve() == app
    assert not shutil.which("nkmonitor-reader")
if shutil.which("getcap"):
    assert not subprocess.check_output(["getcap", str(app)])


def interfaces():
    return sum(":" in line for line in Path("/proc/net/dev").read_text().splitlines()[2:])


with tempfile.TemporaryDirectory(prefix="nkm-smoke-") as folder:
    env = dict(os.environ, XDG_RUNTIME_DIR=folder, XDG_CONFIG_HOME=folder, XDG_CACHE_HOME=folder,
               XDG_DATA_HOME=folder, QT_QPA_PLATFORM="xcb" if args.x11 else "offscreen",
               QT_QUICK_BACKEND="software", QT_QPA_OFFSCREEN_NO_GLX="1", QT_FORCE_STDERR_LOGGING="1",
               LANG="C.UTF-8")

    if args.wayland:
        socket = Path(os.environ["WAYLAND_DISPLAY"])
        assert socket.is_absolute() and socket.is_socket()
        env["QT_QPA_PLATFORM"] = "wayland"

    def invoke(*options):
        capture = subprocess.run([app, *options], cwd=folder, env=env, text=True, timeout=45,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if capture.returncode:
            raise RuntimeError(f"nkmonitor {options} exited {capture.returncode}: {capture.stdout[-1800:]}")
        return capture.stdout

    assert "NkMonitor " + args.version in invoke("--version")
    help_text = invoke("--help")
    for switch in ("--read-only-host", "--check-actions", "--benchmark", "--self-test"):
        assert switch not in help_text
    for scene, theme in (("main", "light"), ("quit", "dark"), ("force", "light")):
        target = Path(folder) / (scene + ".png")
        invoke("--demo", "--theme=" + theme, "--language=en", "--scene=" + scene,
               "--screenshot=" + str(target))
        assert target.stat().st_size > 12000 and target.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n"
    # The disposable Python launcher is outside the monitored process.
    # It must be visible from the installed binary without a service or socket.
    for page in ("cpu", "memory", "network", "disk", "energy"):
        before = interfaces()
        result = invoke("--page=" + page, "--measure=7")
        print(result.strip(), flush=True)
        assert "source=native readOnly=0 sandboxed=0" in result and "failed=0" in result
        assert re.search(r"live interval=2s .*samples=[3-9]\b", result)
        assert re.search(r"CPU_one_core=\d+\.\d+% .*RSS_end=[1-9]\d*KiB", result)
        if page == "cpu":
            assert "cpu valid=1" in result and "native self=1 parent=1" in result
            assert re.search(r"other_rows=[1-9]\d*", result)
        elif page == "memory":
            assert "memory valid=1" in result
        elif page == "disk":
            assert re.search(r"traffic page=3 .*readable=[1-9]\d*", result)
        elif page == "energy":
            assert re.search(r"energy packageWattsAvailable=[01]", result)
        else:
            assert before == interfaces() and before > 0
            assert f"devices={before} validReadRate=1 validWriteRate=1" in result
print("PASS: native ELF, desktop, demo confirmations, external launcher, real interfaces, CPU and RSS")
