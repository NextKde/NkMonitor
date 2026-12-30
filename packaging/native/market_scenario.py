#!/usr/bin/env python3
"""Integration test only. Use the pinned Settings fixture against a private key
created and discarded for this run. Never contact a live catalog or install on
the system. Run as an unprivileged test user in a disposable environment.
"""
import argparse
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile

import market


def exercise(store, opts, catalog):
    app_id = market.APP
    arch = platform.machine()
    root = store.home / ".local/share/nextkde-apps" / app_id
    current = root / "current"
    launcher = store.apps / (app_id + ".NextKdeNative.desktop")
    other = store.apps / (app_id + ".desktop")
    other.write_text("distribution package")
    flatpak = store.state / ("installed-" + app_id + ".json")
    flatpak.write_bytes(catalog.raw({"entry": dict(appId=app_id, sourceId="nextkde", format="flatpak")}))
    external_data = store.home / ".var/app" / app_id
    external_data.mkdir(parents=True)
    (external_data / "keep").write_text("external data")
    retained = {f: f.read_bytes() for f in (other, flatpak, external_data / "keep")}

    def intact():
        assert all(f.read_bytes() == b for f, b in retained.items())

    def publish(payload, doc):
        assert doc["appId"] == app_id and catalog.raw(doc) == payload
        store.count += 1
        release = dict(version=doc["version"], tag="v" + doc["version"], manifest=catalog.b64(payload), signature="")
        entry = dict(key="nkmonitor", appId=app_id, format="native-bundle", manifest="native-release.json",
                     repository="NextKde/NkMonitor", name={"en": "NkMonitor"}, description={"en": "Test catalog"},
                     release=release, status="active")
        data = catalog.raw(dict(schemaVersion=2, sourceId="nextkde", apps=[entry], sequence=store.count,
                                issuedAt="2026-01-01T00:00:00Z", expiresAt="2099-01-01T00:00:00Z"))
        store.cache.write_bytes(catalog.raw(dict(catalog=catalog.b64(data), signature=catalog.b64(store.identity.sign(data)))))

    def confirm(action, code=""):
        plan = store.run(action, "CONFIRMATION_REQUIRED", app=app_id)
        assert plan["otherDesktop"] and plan["unsandboxed"] and plan["architecture"] == arch
        if not code and opts.settings_gui:
            env = dict(os.environ, STORE_GUI_APP=app_id, STORE_GUI_ACTION=action,
                       STORE_GUI_VERSION=plan["version"])
            if "STORE_TEST_CAPTURES" in env:
                env["STORE_GUI_CAPTURE"] = str(Path(env["STORE_TEST_CAPTURES"]) / ("nkmonitor-" + action + ".png"))
            subprocess.run([opts.settings_build.resolve() / "market-gui"], env=env, check=True, timeout=65)
            return store.run("status", app=app_id)
        return store.run(action, code, token=plan["planId"], app=app_id)

    def install(directory, update):
        payload = market.regular(directory / "native-release.json", 16384)
        doc = json.loads(payload)
        bundle = doc["bundles"][arch]
        name = market.market_file(doc["version"], arch)
        assert bundle["asset"] == name
        data = market.regular(directory / name)
        assert market.sha(data) == bundle["sha256"] and len(data) == bundle["size"]
        publish(payload, doc)
        (store.assets / name).write_bytes(data)
        if update:
            assert store.run("status", app=app_id)["updateAvailable"]
            old = os.readlink(current)
        result = confirm("update" if update else "install")
        assert result["installed"] and result["canOpen"] and result["version"] == doc["version"]
        assert result["receipt"]["sha256"] == bundle["sha256"] and result["receipt"]["revision"] == doc["revision"]
        assert os.readlink(current) == "versions/" + bundle["sha256"] and launcher.is_symlink()
        assert (current / "launch.desktop").read_bytes() == launcher.read_bytes()
        if update:
            assert old != os.readlink(current) and (root / old / "bin/app").is_file()
        intact()
        print("PASS", "update" if update else "install", doc["version"], arch, bundle["sha256"], flush=True)
        return doc

    if opts.previous:
        install(opts.previous, False)
    doc = install(opts.package, bool(opts.previous))
    assert doc["version"] == opts.version and doc["revision"] == opts.revision
    # Failure after a signed catalog advances must leave the active entry intact.
    download = doc["bundles"][arch]
    original = (store.assets / download["asset"]).read_bytes()
    before = os.readlink(current), os.readlink(launcher), launcher.read_bytes(), (current / "bin/app").read_bytes()
    major, minor, patch = doc["version"].split(".")
    later = f"{major}.{minor}.{int(patch) + 1}"
    wrong = dict(download, asset=market.market_file(later, arch), sha256="0" * 64)
    invalid = dict(doc, version=later, revision="b" * 40, bundles={arch: wrong})
    publish(catalog.raw(invalid), invalid)
    (store.assets / wrong["asset"]).write_bytes(original)
    confirm("update", "NATIVE_HASH")
    assert before == (os.readlink(current), os.readlink(launcher), launcher.read_bytes(), (current / "bin/app").read_bytes())
    assert store.run("status", app=app_id)["canOpen"]
    # This is a separate, explicit application test, after the installer exits.
    smoke = [sys.executable, "-B", Path(__file__).with_name("smoke.py"), opts.version, "--market", "--prefix", current]
    subprocess.run(smoke + (["--wayland"] if opts.wayland else []), check=True, timeout=175)
    intact()
    publish(catalog.raw(doc), doc)
    confirm("uninstall")
    assert not root.exists() and not launcher.is_symlink()
    intact()
    print("PASS failed update preserved launcher and executable, native uninstall kept system and Flatpak fixtures")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("settings_tests", type=Path)
    parser.add_argument("settings_build", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("version")
    parser.add_argument("revision")
    parser.add_argument("--previous", type=Path)
    parser.add_argument("--wayland", action="store_true")
    parser.add_argument("--settings-gui", action="store_true")
    opts = parser.parse_args()
    if not __debug__ or not os.getuid() or os.getuid() != os.geteuid():
        raise SystemExit("Run in an unprivileged test user session with assertions active")
    market.identity(opts.version, opts.revision)
    sys.path.insert(0, str(opts.settings_tests.resolve()))
    sys.argv = [sys.argv[0], str(opts.settings_build.resolve())]
    import transactions
    with tempfile.TemporaryDirectory(prefix="nkm-test-") as home:
        exercise(transactions.Store(Path(home)), opts, transactions)


if __name__ == "__main__":
    main()
