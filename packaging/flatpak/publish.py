#!/usr/bin/env python3
"""Publish only the exact artifact set built and installed by this successful CI run."""
import base64
import json
import os
import subprocess
import tempfile
from pathlib import Path

from build import (APP, APP_ASSET, ARCH, DIST, EXPECTED, REF, ROOT, VERSION, check,
                   check_checkout, check_metadata, digest, output, run)
from bundle_metadata import bundle_metadata_and_size


def main():
    repo = os.environ["GITHUB_REPOSITORY"]
    revision, pin = check_checkout()
    tag = "v" + VERSION
    check(repo == "NextKde/NkMonitor" and os.environ["GITHUB_REF"] == "refs/heads/main", "Main repository only")
    check(revision == os.environ["GITHUB_SHA"] == output("gh", "api", f"repos/{repo}/git/ref/heads/main", "--jq", ".object.sha"), "Stale main")
    assets = sorted(EXPECTED | {"SHA256SUMS"})
    check(sorted(f.name for f in DIST.iterdir()) == assets, "Unexpected assets")
    check(all((DIST / f).is_file() and not (DIST / f).is_symlink() for f in assets), "Unsafe path")
    run("sha256sum", "--check", "--strict", "SHA256SUMS", cwd=DIST)
    hashes = "".join(f"{digest(DIST / n)}  {n}\n" for n in sorted(EXPECTED))
    check((DIST / "SHA256SUMS").read_text() == hashes, "Checksums differ from expected asset set")
    plan = json.loads((DIST / "flatpak-release.json").read_text())
    check(plan["schemaVersion"] == 2 and plan["appId"] == APP and plan["version"] == VERSION and
          plan["revision"] == revision, "Release plan mismatch")
    spec = json.loads((DIST / f"{APP}.build-environment.json").read_text())
    check(spec["ui"] == pin and spec["source"] == revision, "Unverified source pins")
    bundle = plan["bundles"][ARCH]
    meta, installed_size = bundle_metadata_and_size(DIST / APP_ASSET)
    check_metadata(meta)
    check(bundle["ref"] == REF and bundle["asset"] == APP_ASSET and bundle["sha256"] == digest(DIST / APP_ASSET)
          and base64.b64decode(bundle["metadata"], validate=True) == meta and bundle["installedSize"] == installed_size,
          "Bundle/plan mismatch")
    # Refuse to replace any existing tag, draft or published release.
    tags = json.loads(output("gh", "api", f"repos/{repo}/git/matching-refs/tags/{tag}"))
    check(not any(r["ref"] == "refs/tags/" + tag for r in tags), "Tag already exists")
    existing = output("gh", "api", "--paginate", f"repos/{repo}/releases", "--jq", ".[].tag_name")
    check(tag not in existing.splitlines(), "Release already exists")
    notes = ROOT / f"packaging/releases/{tag}.md"
    run("gh", "release", "create", tag, "--repo", repo, "--draft", "--title", f"NkMonitor {tag}",
        "--target", revision, "--notes-file", notes, *[str(DIST / f) for f in assets])
    releases = json.loads(output("gh", "api", f"repos/{repo}/releases?per_page=100"))
    drafts = [r for r in releases if r["tag_name"] == tag and r["draft"] and r["target_commitish"] == revision]
    check(len(drafts) == 1, "Cannot uniquely identify the draft")
    draft = drafts[0]
    check(sorted(a["name"] for a in draft["assets"]) == assets, "Draft is incomplete")
    with tempfile.TemporaryDirectory() as d:
        for asset in draft["assets"]:
            name = asset["name"]
            path = Path(d) / name
            with path.open("xb") as stream:
                subprocess.run(["gh", "api", "-H", "Accept: application/octet-stream",
                                f"repos/{repo}/releases/assets/{asset['id']}"], check=True, stdout=stream)
            check(digest(path) == digest(DIST / name), f"Draft integrity check failed for {name}")
    check(revision == output("gh", "api", f"repos/{repo}/git/ref/heads/main", "--jq", ".object.sha"), "Main advanced")
    published = json.loads(output("gh", "api", "-X", "PATCH", f"repos/{repo}/releases/{draft['id']}",
                                  "-F", "draft=false", "-f", "make_latest=true"))
    check(not published["draft"] and published["tag_name"] == tag, "Release is still a draft")
    print(published["html_url"])


if __name__ == "__main__":
    main()
