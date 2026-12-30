#!/usr/bin/env python3
"""Export tracked files and the locked Kos.Ui build inputs, with no checkout state."""
from pathlib import Path
import hashlib
import io
import json
import re
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parents[2]
UI = "third_party/nextkdeAppDemo"
PIN = (ROOT / "KOS_UI_REVISION").read_text().strip()
VERSION = re.search(r"project\(NkMonitor VERSION (\d+\.\d+\.\d+) ", (ROOT / "CMakeLists.txt").read_text()).group(1)
TOP = f"NkMonitor-{VERSION}"


def git(*args, repo=ROOT):
    return subprocess.check_output(["git", *args], cwd=repo)


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def write_source(dest):
    source = git("rev-parse", "HEAD").decode().strip()
    if not re.fullmatch("[a-f0-9]{40}", PIN) or git("rev-parse", "HEAD:" + UI).decode().strip() != PIN:
        raise ValueError("Kos.Ui pin and Git submodule differ")
    if git("rev-parse", "HEAD", repo=ROOT / UI).decode().strip() != PIN:
        raise ValueError("Check out the pinned Kos.Ui revision")
    epoch = int(git("log", "-1", "--format=%ct"))
    archive = dest / f"{TOP}-source.tar.xz"
    with tarfile.open(archive, mode="x:xz", preset=3) as tar:
        def add(name, body, mode=0o644):
            entry = tarfile.TarInfo(f"{TOP}/{name}")
            entry.size, entry.mtime, entry.mode = len(body), epoch, mode
            tar.addfile(entry, io.BytesIO(body))

        for repo, prefix, ref in ((ROOT, "", source), (ROOT / UI, UI + "/", PIN)):
            if git("status", "--porcelain", "--untracked-files=no", repo=repo):
                raise ValueError("Tracked files differ from the release source")
            with tarfile.open(fileobj=io.BytesIO(git("archive", "--format=tar", ref, repo=repo))) as src:
                for item in src:
                    if item.isdir():
                        continue
                    if prefix and item.name not in ("LICENSE", "NOTICE.md") and not item.name.startswith(("shared/qml/", "shared/Icons/")):
                        continue
                    if not item.isfile() or item.name.startswith("/") or ".." in Path(item.name).parts:
                        raise ValueError("Only regular source files are allowed")
                    add(prefix + item.name, src.extractfile(item).read(), 0o755 if item.mode & 0o111 else 0o644)
        add(UI + "/SNAPSHOT_REVISION", (PIN + "\n").encode())
        add("SOURCE_REVISION", (source + "\n").encode())
    digest = sha256(archive)
    recipe = (ROOT / "packaging/native/PKGBUILD.in").read_text()
    (dest / "PKGBUILD").write_text(recipe.replace("@VERSION@", VERSION).replace("@SHA256@", digest))
    record = dict(version=VERSION, revision=source, ui=PIN, source=archive.name, sha256=digest, epoch=epoch)
    (dest / "source.json").write_text(json.dumps(record, indent=2) + "\n")
    print(source, archive.name, digest)


if __name__ == "__main__":
    folder = ROOT / "artifacts/source"
    folder.mkdir(parents=True, exist_ok=False)
    write_source(folder)
