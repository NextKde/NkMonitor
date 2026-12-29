#!/usr/bin/env python3
"""Build the exact checked-out application, reader and matching release sources."""
import base64
import configparser
import hashlib
import json
import re
import subprocess
import tarfile
from pathlib import Path

from bundle_metadata import bundle_metadata_and_size

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / "build" / "flatpak"
DIST = WORK / "artifacts"
APP = "org.nextkde.NkMonitor"
ARCH = "x86_64"
UI = "third_party/nextkdeAppDemo"
VERSION = re.search(r"project\(NkMonitor VERSION (\d+\.\d+\.\d+)", (ROOT / "CMakeLists.txt").read_text())[1]
RUNTIME = f"org.kde.Platform/{ARCH}/6.11"
REF = f"app/{APP}/{ARCH}/stable"
APP_ASSET = f"{APP}-{VERSION}-{ARCH}.flatpak"
SOURCE_ASSET = f"{APP}.Sources-{VERSION}-{ARCH}.flatpak"
READER_ASSET = f"NkMonitor-reader-{VERSION}-{ARCH}.tar.xz"
TAR_ASSET = f"NkMonitor-{VERSION}-source.tar.xz"
EXPECTED = {APP_ASSET, SOURCE_ASSET, READER_ASSET, TAR_ASSET, "flatpak-release.json",
            f"{APP}.build-environment.json", f"{APP}.build-manifest.json"}


def output(*cmd, cwd=ROOT):
    return subprocess.check_output(cmd, text=True, cwd=cwd).strip()


def run(*cmd, cwd=ROOT):
    subprocess.run(cmd, cwd=cwd, check=True)


def check(condition, why):
    if not condition:
        raise ValueError(why)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def write_json(path, obj):
    path.write_text(json.dumps(obj, indent=2, ensure_ascii=False) + "\n")


def check_checkout():
    revision = output("git", "rev-parse", "HEAD")
    check(re.fullmatch("[0-9a-f]{40}", revision), "Unexpected source revision")
    check(not output("git", "status", "--porcelain", "--untracked-files=no"), "Dirty source checkout")
    pin = (ROOT / "KOS_UI_REVISION").read_text().strip()
    check(output("git", "ls-files", "--stage", UI) == f"160000 {pin} 0\t{UI}", "Invalid UI gitlink")
    check(output("git", "rev-parse", "HEAD", cwd=ROOT / UI) == pin, "UI has not been checked out at its pin")
    check(not output("git", "status", "--porcelain", cwd=ROOT / UI), "Unexpected UI changes")
    check(output("git", "config", "-f", ".gitmodules", "submodule.nextkdeAppDemo.url") ==
          "https://github.com/NextKde/nextkdeAppDemo.git", "Unexpected UI repository")
    return revision, pin


def check_metadata(metadata):
    config = configparser.ConfigParser(interpolation=None)
    config.optionxform = str
    config.read_string(metadata.decode())
    check(config["Application"]["name"] == APP and config["Application"]["runtime"] == RUNTIME, "Incorrect Flatpak ID or runtime")
    check(config["Application"]["command"] == "nkmonitor", "Unexpected launcher")
    context = dict(config["Context"])
    # Flatpak 1.14.6 adds the x11 bit when parsing fallback-x11
    # (flatpak-context.c:1084). flatpak-run.c:1801 gives fallback precedence:
    # when a Wayland socket is bound, it does not expose the X11 socket.
    sockets = set(context.pop("sockets", "").split(";")) - {""}
    fallback = {"wayland", "fallback-x11"}
    check(sockets in (fallback, fallback | {"x11"}), f"Unexpected sandbox sockets {sorted(sockets)}")
    allow = {"shared": {"ipc"}, "devices": {"dri"},
             "filesystems": {"xdg-config/kdeglobals:ro"}}
    for key, value in context.items():
        check(set(value.strip(";").split(";")) - {""} <= allow.get(key, set()), f"Unexpected sandbox access {key}={value}")
    check(config.get("Session Bus Policy", "org.freedesktop.Flatpak", fallback="") == "", "No host execution interface")
    for section in config.sections():
        if section.startswith("Extension "):
            check(config.getboolean(section, "autodelete", fallback=False), "Unexpected required extension")


def plan(bundle, repo, revision):
    metadata, size = bundle_metadata_and_size(bundle)
    repo_data = subprocess.check_output(["ostree", f"--repo={repo}", "cat", REF, "/metadata"])
    check(metadata == repo_data and size > 0, "Inconsistent bundle metadata")
    check_metadata(metadata)
    commit = output("ostree", f"--repo={repo}", "rev-parse", REF)
    check(re.fullmatch("[0-9a-f]{64}", commit), "Invalid OSTree revision")
    return {"schemaVersion": 2, "appId": APP, "version": VERSION, "revision": revision,
            "bundles": {ARCH: {"ref": REF, "asset": bundle.name, "commit": commit, "installedSize": size,
                                "sha256": digest(bundle), "size": bundle.stat().st_size,
                                "metadata": base64.b64encode(metadata).decode(),
                                "metadataSha256": hashlib.sha256(metadata).hexdigest(),
                                "runtime": {"ref": "runtime/" + RUNTIME}, "requiredExtensions": []}}}


def archive_sources(pin):
    # Walk only the committed files. Never include a checkout's .git directory,
    # build cache, private environment, local results or credentials.
    prefix = f"NkMonitor-{VERSION}"
    with tarfile.open(DIST / TAR_ASSET, "w:xz", preset=3) as tar:
        for src in (ROOT, ROOT / UI):
            for f in subprocess.check_output(["git", "ls-files", "-z"], cwd=src).decode().split("\0"):
                if not f or (src == ROOT and f == UI):
                    continue
                if src != ROOT and f not in ("LICENSE", "NOTICE.md") and not f.startswith(("shared/qml/", "shared/Icons/")):
                    continue
                p = src / f
                check(p.is_file() and not p.is_symlink(), "Unexpected source entry")
                tar.add(p, f"{prefix}/{p.relative_to(ROOT)}", recursive=False)
        marker = WORK / "SNAPSHOT_REVISION"
        marker.write_text(pin + "\n")
        tar.add(marker, f"{prefix}/{UI}/SNAPSHOT_REVISION")


def build_reader():
    stage = WORK / "reader"
    run("cmake", "-S", ROOT, "-B", stage, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DNKMONITOR_READER_ONLY=ON")
    run("cmake", "--build", stage, "--parallel", "2")
    run(stage / "nkmonitor-reader", "--help")
    with tarfile.open(DIST / READER_ASSET, "w:xz") as tar:
        for src, dest in [(stage / "nkmonitor-reader", "nkmonitor-reader"), (ROOT / "LICENSE", "LICENSE"),
                          (ROOT / "NOTICE.md", "NOTICE.md"), (ROOT / "packaging/flatpak/README.md", "README.md")]:
            tar.add(src, "NkMonitor-reader/" + dest, recursive=False)


def main():
    revision, pin = check_checkout()
    check(not DIST.exists(), "Use a clean build directory")
    DIST.mkdir(parents=True)
    build_reader()
    archive_sources(pin)
    manifest = json.loads((ROOT / f"packaging/flatpak/{APP}.json").read_text())
    manifest["modules"][-1]["sources"] = [
        {"type": "git", "url": "https://github.com/NextKde/NkMonitor.git", "commit": revision, "disable-submodules": True},
        {"type": "git", "url": "https://github.com/NextKde/nextkdeAppDemo.git", "commit": pin,
         "dest": UI, "disable-submodules": True}]
    spec = DIST / f"{APP}.build-manifest.json"
    write_json(spec, manifest)
    environment = {"source": revision, "ui": pin}
    for role in ("runtime", "sdk"):
        ref = f"{manifest[role]}/{ARCH}/6.11"
        environment[role] = {"ref": ref, "commit": output("flatpak", "--user", "info", "--show-commit", ref)}
    repo = WORK / "repo"
    run("flatpak-builder", "--user", f"--arch={ARCH}", "--default-branch=stable", "--disable-rofiles-fuse",
        "--bundle-sources", "--jobs=2", f"--state-dir={WORK / 'state'}", f"--repo={repo}", WORK / "app", spec)
    for role in ("runtime", "sdk"):
        entry = environment[role]
        check(output("flatpak", "--user", "info", "--show-commit", entry["ref"]) == entry["commit"], "Runtime changed mid-build")
    write_json(DIST / f"{APP}.build-environment.json", environment)
    run("flatpak", "build-bundle", f"--arch={ARCH}", repo, DIST / APP_ASSET, APP, "stable")
    run("flatpak", "build-bundle", "--runtime", f"--arch={ARCH}", repo, DIST / SOURCE_ASSET, APP + ".Sources", "stable")
    write_json(DIST / "flatpak-release.json", plan(DIST / APP_ASSET, repo, revision))
    check({p.name for p in DIST.iterdir()} == EXPECTED, "Unexpected artifact set")
    (DIST / "SHA256SUMS").write_text("".join(f"{digest(DIST / name)}  {name}\n" for name in sorted(EXPECTED)))
    print(f"Built {APP_ASSET} at {revision}")


if __name__ == "__main__":
    main()
