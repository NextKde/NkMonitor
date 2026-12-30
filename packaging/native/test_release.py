#!/usr/bin/env python3
"""Negative tests for publishing. No GitHub access or real releases."""
import unittest

import market

from publish import ARCHES, check_jobs, check_release, inventory


class ReleaseTests(unittest.TestCase):
    version = "0.2.0"

    def test_inventory(self):
        expected = inventory(self.version)
        self.assertEqual(len(set(expected.values())), 8)
        self.assertEqual(expected["debian13-aarch64"], "nkmonitor_0.2.0-1.deb13_arm64.deb")
        self.assertEqual(expected["fedora44-x86_64"], "nkmonitor-0.2.0-1.fc44.x86_64.rpm")
        self.assertEqual(expected["arch-aarch64"], "nkmonitor-0.2.0-1-aarch64.pkg.tar.xz")
        with self.assertRaises(ValueError):
            inventory("../0.2.0")

    def test_native_matrix(self):
        jobs = []
        for item in ["Pinned native source", "Build native-bundle archives",
                     *(f"Market {d} / {a}" for d in ("debian13", "ubuntu2604") for a in ARCHES), *(f"Native host / {a}" for a in ARCHES),
                     *(f"{distro} / {a}" for distro in ("debian13", "ubuntu2604", "fedora44") for a in ARCHES),
                     "arch / x86_64", "arch / aarch64"]:
            runner = "ubuntu-26.04" if item.startswith("Native host") else "ubuntu-24.04"
            jobs.append(dict(name=item, status="completed", conclusion="success",
                             labels=[runner + ("-arm" if item.endswith("aarch64") else "")]))
        check_jobs(jobs, self.version)
        for bad in (jobs[:-1], jobs + jobs[-1:], [*jobs[:-1], jobs[0]]):
            with self.assertRaises(ValueError):
                check_jobs(bad, self.version)
        for change in (dict(conclusion="skipped"), dict(conclusion="failure"),
                       dict(labels=["ubuntu-26.04"]), dict(status="pending")):
            bad = [dict(j) for j in jobs]
            bad[2].update(change)
            with self.assertRaises(ValueError):
                check_jobs(bad, self.version)

    def test_market(self):
        revision = "1" * 40
        data = market.manifest(self.version, revision, {arch: {} for arch in ARCHES})
        self.assertEqual(data, market.manifest(self.version, revision, {arch: {} for arch in reversed(ARCHES)}))
        self.assertTrue(data.endswith(b"\n"))
        with self.assertRaises(ValueError):
            market.manifest(self.version, revision, {ARCHES[0]: {}})
        with self.assertRaises(ValueError):
            market.manifest(self.version, "latest", {arch: {} for arch in ARCHES})
        with self.assertRaises(ValueError):
            market.make_tar({"bin/app": b"payload", "install.sh": b"false"})
        with self.assertRaises(ValueError):
            market.elf(b"#!/bin/sh\n" + bytes(64), "x86_64")
        with self.assertRaises(ValueError):
            market.elf(b"\x7fELF\x02\x01\x01" + bytes(9) + b"\x03\x00\x3e\x00" + bytes(64), "aarch64")

    def test_draft(self):
        revision = "a" * 40
        asset = {"name": "PKGBUILD", "state": "uploaded", "size": 15, "digest": "sha256:" + "b" * 64}
        expected = {"PKGBUILD": (15, asset["digest"])}
        draft = dict(draft=True, prerelease=False, body="test", tag_name="v0.2.0",
                     target_commitish=revision, assets=[asset])
        args = ("v0.2.0", revision, "test", expected, True)
        self.assertEqual(check_release(draft, *args), set())
        self.assertEqual(check_release(dict(draft, assets=[]), *args), {"PKGBUILD"})
        for change in (dict(draft=False), dict(target_commitish="b" * 40), dict(assets=[asset, asset]),
                       dict(assets=[dict(asset, digest="bad")]), dict(assets=[dict(asset, size=0)]),
                       dict(assets=[dict(asset, name="unexpected")])):
            with self.assertRaises(ValueError):
                check_release(dict(draft, **change), *args)


if __name__ == "__main__":
    unittest.main()
