#!/usr/bin/env python3
"""Build a native-bundle v1 from the two tested Debian 13 application payloads.

Only the application ELF, reviewed notices and one rendered icon are included.
No package maintainer scripts, desktop commands, Qt libraries or helpers travel
in the tar. The same tar is then installed on two independent Linux userspaces.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import struct
import subprocess
import tarfile
import tempfile

APP = "org.nextkde.NkMonitor"
ABI = "glibc-2.34-qt-6.8"
ARCHES = {"x86_64": ("amd64", 62, "/lib64/ld-linux-x86-64.so.2"),
          "aarch64": ("arm64", 183, "/lib/ld-linux-aarch64.so.1")}
LICENSES = ("Kos.Ui-LICENSE", "Kos.Ui-NOTICE.md", "LICENSE", "LICENSE.Framework7", "NOTICE.md", "provenance.json")
ICON = f"usr/share/icons/hicolor/scalable/apps/{APP}.svg"
LIMIT = 32 * 1024 * 1024
LIBRARIES = {"libQt6Core.so.6", "libQt6Quick.so.6", "libQt6QuickControls2.so.6", "libQt6Qml.so.6",
             "libQt6QmlModels.so.6", "libQt6Gui.so.6", "libQt6Network.so.6", "libQt6DBus.so.6",
             "libQt6Svg.so.6", "libQt6Widgets.so.6", "libstdc++.so.6", "libgcc_s.so.1", "libm.so.6", "libc.so.6"}
CEILINGS = {"GLIBC": (2, 34), "GLIBCXX": (3, 4, 29), "CXXABI": (1, 3, 13),
            "Qt": (6, 8), "GCC": (4, 8)}


def check(ok, error):
    if not ok:
        raise ValueError(error)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def encode(doc):
    return json.dumps(doc, sort_keys=True, separators=(",", ":"), allow_nan=False).encode() + b"\n"


def regular(path, max_size=LIMIT):
    check(not path.is_symlink() and path.is_file() and 0 < path.stat().st_size <= max_size,
          "Expected bounded regular file " + path.name)
    return path.read_bytes()


def identity(version, revision):
    check(re.fullmatch(r"(0|[1-9]\d{0,8})(\.(0|[1-9]\d{0,8})){2}", version, flags=re.ASCII)
          and re.fullmatch("[0-9a-f]{40}", revision), "Invalid native release identity")


def elf(binary, arch):
    check(arch in ARCHES and 64 <= len(binary) < LIMIT, "Unsupported CPU or executable size")
    _, machine, interpreter = ARCHES[arch]
    check(binary[:7] == b"\x7fELF\x02\x01\x01" and struct.unpack_from("<HH", binary, 16) == (3, machine),
          "Expected the selected architecture's 64-bit PIE")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "app"
        path.write_bytes(binary)
        report = subprocess.check_output(["readelf", "-W", "-l", "-d", "-V", path],
                                         env={"LC_ALL": "C", "PATH": "/usr/bin:/bin"}, text=True, timeout=10)
    check(re.findall(r"Requesting program interpreter: ([^\]]+)", report) == [interpreter], "Invalid interpreter")
    check(not re.search(r"\((RPATH|RUNPATH|AUDIT|DEPAUDIT|FILTER|AUXILIARY)\)", report), "Unexpected loader path")
    libs = set(re.findall(r"\(NEEDED\).*?\[(.+?)\]", report))
    check({"libQt6Core.so.6", "libQt6Quick.so.6", "libc.so.6"} <= libs <= LIBRARIES, "Unexpected library")
    versions = re.findall(r"Name: (\S+) ", report)
    check(versions and "Qt_6" in versions, "Missing symbol versions")
    for name in versions:
        match = re.fullmatch(r"(GLIBC|GLIBCXX|CXXABI|Qt|GCC)_([0-9]+(?:\.[0-9]+)*)", name)
        check(match and tuple(map(int, match[2].split("."))) <= CEILINGS[match[1]],
              "Unsupported public ABI requirement " + name)


def extract_deb(folder, arch, version):
    deb_arch = ARCHES[arch][0]
    name = f"nkmonitor_{version}-1.deb13_{deb_arch}.deb"
    source = folder / name
    check(regular(folder / "SHA256SUMS", 4096) == f"{sha(regular(source))}  {name}\n".encode(),
          "Debian input checksum mismatch")
    for field, expected in (("Package", "nkmonitor"), ("Version", version + "-1.deb13"), ("Architecture", deb_arch)):
        actual = subprocess.check_output(["dpkg-deb", "-f", source, field], timeout=10).decode().strip()
        check(actual == expected, "Debian package identity mismatch")
    wanted = {"usr/bin/nkmonitor": "bin/app", ICON: "icon.svg"}
    wanted.update({"usr/share/licenses/nkmonitor/" + n: "licenses/" + n for n in LICENSES})
    payload = {}
    # Read reviewed paths only. Never ask dpkg to install or unpack to disk.
    with subprocess.Popen(["dpkg-deb", "--fsys-tarfile", source], stdout=subprocess.PIPE) as process:
        with tarfile.open(fileobj=process.stdout, mode="r|") as archive:
            for item in archive:
                path = item.name.removeprefix("./")
                if path not in wanted:
                    continue
                destination = wanted[path]
                check(item.isreg() and not item.mode & 0o6000 and destination not in payload
                      and 0 < item.size <= (LIMIT if destination == "bin/app" else 1024 * 1024), "Invalid input file")
                payload[destination] = archive.extractfile(item).read()
        process.stdout.read()
        check(process.wait(timeout=20) == 0, "Debian archive read failed")
    check(payload.keys() == set(wanted.values()), "Incomplete application or licenses")
    elf(payload["bin/app"], arch)
    return payload


def make_tar(files):
    check(set(files) == {"bin/app", "share/icon.png", *("licenses/" + n for n in LICENSES)},
          "Unexpected market package contents")
    png = files["share/icon.png"]
    check(len(png) <= 512 * 1024 and png[:8] == b"\x89PNG\r\n\x1a\n"
          and len(png) > 32 and struct.unpack_from(">II", png, 16) == (128, 128), "Invalid market icon")
    data = io.BytesIO()
    with tarfile.open(fileobj=data, mode="w", format=tarfile.USTAR_FORMAT) as stream:
        for name, content in sorted(files.items()):
            check(0 < len(content) <= (LIMIT if name == "bin/app" else 1024 * 1024), "Invalid file size")
            item = tarfile.TarInfo(name)
            item.mode = 0o755 if name == "bin/app" else 0o644
            item.size = len(content)
            stream.addfile(item, io.BytesIO(content))
    check(data.tell() <= LIMIT, "Native archive exceeds the Settings transfer limit")
    return data.getvalue()


def market_file(version, arch):
    check(arch in ARCHES, "Unknown native architecture")
    return f"{APP}-{version}-linux-{arch}.tar"


def descriptor(version, arch, files, data):
    return dict(abi=ABI, asset=market_file(version, arch), entry="bin/app", os="linux",
                sha256=sha(data), size=len(data), installedSize=sum(map(len, files.values())))


def manifest(version, revision, bundles):
    identity(version, revision)
    check(set(bundles) == set(ARCHES), "A release requires both native architectures")
    return encode(dict(appId=APP, bundles=bundles, format="native-bundle",
                       layoutVersion=1, revision=revision, schemaVersion=2, version=version))


def sums(blobs):
    return "".join(f"{sha(data)}  {name}\n" for name, data in sorted(blobs.items())).encode()


def render(svg):
    return subprocess.check_output(["rsvg-convert", "--width", "128", "--height", "128"],
                                   input=svg, timeout=15)


def produce(inputs, version, revision):
    identity(version, revision)
    bundles, blobs = {}, {}
    for arch in ARCHES:
        files = extract_deb(inputs / ("nkmonitor-debian13-" + arch), arch, version)
        files["share/icon.png"] = render(files.pop("icon.svg"))
        data = make_tar(files)
        bundles[arch] = descriptor(version, arch, files, data)
        blobs[market_file(version, arch)] = data
    blobs["native-release.json"] = manifest(version, revision, bundles)
    return blobs


def verify(inputs, folder, version, revision):
    """Rebuild byte for byte from the exact same tested release inputs."""
    check(not folder.is_symlink() and folder.is_dir(), "Missing market outputs")
    expected = produce(inputs, version, revision)
    expected["SHA256SUMS"] = sums(expected)
    check({p.name for p in folder.iterdir()} == set(expected), "Incorrect market inventory")
    for name, data in expected.items():
        check(regular(folder / name) == data, "Market artifact does not match Debian input: " + name)
    return [folder / name for name in sorted(expected) if name != "SHA256SUMS"]


def install_input(folder, version, revision, manifest_sha, arch):
    """Verify before sending the selected archive to the Settings test adapter."""
    identity(version, revision)
    data = regular(folder / "native-release.json", 16384)
    check(sha(data) == manifest_sha, "Manifest differs from the producer")
    bundles = json.loads(data)["bundles"]
    check(data == manifest(version, revision, bundles), "Wrong manifest identity")
    for cpu in ARCHES:
        name = market_file(version, cpu)
        blob = regular(folder / name)
        bundle = bundles[cpu]
        check(bundle["asset"] == name and bundle["sha256"] == sha(blob) and bundle["size"] == len(blob),
              "Published byte mismatch")
    check(arch in ARCHES, "Incorrect runner CPU")
    print("Verified", version, revision, arch, bundles[arch]["sha256"], flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("operation", choices=["build", "verify", "check"])
    parser.add_argument("version")
    parser.add_argument("revision")
    parser.add_argument("folder", type=Path)
    parser.add_argument("--inputs", type=Path, default=Path("inputs"))
    parser.add_argument("--manifest-sha")
    parser.add_argument("--arch", choices=ARCHES)
    args = parser.parse_args()
    if args.operation == "check":
        install_input(args.folder, args.version, args.revision, args.manifest_sha, args.arch)
        return
    if args.operation == "build":
        result = produce(args.inputs, args.version, args.revision)
        args.folder.mkdir()
        for name, data in result.items():
            (args.folder / name).write_bytes(data)
        (args.folder / "SHA256SUMS").write_bytes(sums(result))
    verify(args.inputs, args.folder, args.version, args.revision)
    print((args.folder / "SHA256SUMS").read_text(), end="")


if __name__ == "__main__":
    main()
