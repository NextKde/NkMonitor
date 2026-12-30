#!/usr/bin/env python3
"""Publish the exact packages that passed the protected main workflow."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import time

import market

REPO = "NextKde/NkMonitor"
API = "repos/" + REPO
SOURCE = "nkmonitor-source"
ARCHES = ("x86_64", "aarch64")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def inventory(version):
    require(re.fullmatch(r"\d+\.\d+\.\d+", version), "Invalid version")
    result = {"arch-x86_64": f"nkmonitor-{version}-1-x86_64.pkg.tar.zst",
              "arch-aarch64": f"nkmonitor-{version}-1-aarch64.pkg.tar.xz"}
    for arch, deb in zip(ARCHES, ("amd64", "arm64")):
        result["debian13-" + arch] = f"nkmonitor_{version}-1.deb13_{deb}.deb"
        result["ubuntu2604-" + arch] = f"nkmonitor_{version}-1.ubuntu26.04_{deb}.deb"
        result["fedora44-" + arch] = f"nkmonitor-{version}-1.fc44.{arch}.rpm"
    return result


def check_jobs(jobs, version):
    required = {"Pinned native source", *("Native host / " + arch for arch in ARCHES)}
    required.add("Build native-bundle archives")
    required.update(f"Market {distro} / {arch}" for distro in ("debian13", "ubuntu2604") for arch in ARCHES)
    required.update(key.replace("-", " / ") for key in inventory(version))
    require(len(jobs) == len(required) and {job["name"] for job in jobs} == required, "Incomplete build matrix")
    for job in jobs:
        require(job["conclusion"] == "success" and job["status"] == "completed", "Unsuccessful build or test")
        arm = job["name"].endswith("aarch64")
        host = job["name"].startswith("Native host")
        runner = ("ubuntu-26.04" if host else "ubuntu-24.04") + ("-arm" if arm else "")
        require(runner in job["labels"], "Unexpected build runner")


def check_dir(folder, names):
    require(folder.is_dir() and not folder.is_symlink(), "Missing artifact directory")
    require({p.name for p in folder.iterdir()} == set(names), "Incorrect contents of " + str(folder))
    require(all(p.is_file() and not p.is_symlink() and p.stat().st_size for p in folder.iterdir()),
            "Artifact must be a nonempty regular file")


def prepare(inputs, dist, version, revision, pin):
    plan = inventory(version)
    require({p.name for p in inputs.iterdir()} == {SOURCE, "nkmonitor-market", *("nkmonitor-" + item for item in plan)},
            "Missing or extra distribution")
    source = inputs / SOURCE
    archive = f"NkMonitor-{version}-source.tar.xz"
    check_dir(source, {archive, "source.json", "PKGBUILD"})
    meta = json.loads((source / "source.json").read_bytes())
    require((meta["version"], meta["revision"], meta["ui"], meta["source"]) ==
            (version, revision, pin, archive), "Wrong source or UI revision")
    sha = digest(source / archive)
    require(meta["sha256"] == sha, "Source hash mismatch")
    recipe = Path("packaging/native/PKGBUILD.in").read_text().replace("@VERSION@", version).replace("@SHA256@", sha)
    require((source / "PKGBUILD").read_text() == recipe, "Unexpected Arch recipe")
    with tarfile.open(source / archive, mode="r:xz") as src:
        root = "NkMonitor-" + version + "/"
        for path, value in [("SOURCE_REVISION", revision), ("third_party/nextkdeAppDemo/SNAPSHOT_REVISION", pin)]:
            require(src.extractfile(root + path).read().decode().strip() == value, "Wrong archive revision")
    files = list(source.iterdir())
    for item, name in plan.items():
        folder = inputs / ("nkmonitor-" + item)
        check_dir(folder, {name, "SHA256SUMS"})
        require((folder / "SHA256SUMS").read_text() == digest(folder / name) + "  " + name + "\n",
                "Native package digest mismatch")
        files.append(folder / name)
    # Compare exact archive bytes and manifest to the two tested Debian
    # artifacts again before the first write to a GitHub release.
    files.extend(market.verify(inputs, inputs / "nkmonitor-market", version, revision))
    dist.mkdir()
    for file in files:
        shutil.copyfile(file, dist / file.name)
    (dist / "SHA256SUMS").write_text("".join(f"{digest(p)}  {p.name}\n" for p in sorted(dist.iterdir())))
    return {p.name: (p.stat().st_size, "sha256:" + digest(p)) for p in dist.iterdir()}


def gh(*args, payload=None):
    buf = json.dumps(payload).encode() if payload is not None else None
    return subprocess.check_output(["gh", *args], input=buf)


def api(endpoint, method="GET", payload=None):
    extra = ("--input", "-") if payload is not None else ()
    return json.loads(gh("api", "--method", method, API + "/" + endpoint, *extra, payload=payload))


def check_main(revision, tag):
    require(api("git/ref/heads/main")["object"]["sha"] == revision, "main advanced")
    refs = api("git/matching-refs/tags/" + tag)
    require(not any(r["ref"] == "refs/tags/" + tag for r in refs), "Tag already exists")


def check_release(release, tag, revision, notes, expected, draft):
    require(release["draft"] is draft and not release["prerelease"] and release["tag_name"] == tag
            and release["target_commitish"] == revision and release["body"].strip() == notes.strip(),
            "Unexpected release, target or notes")
    assets = release["assets"]
    seen = set()
    for asset in assets:
        name = asset["name"]
        require(asset["state"] == "uploaded" and name in expected and name not in seen and
                (asset["size"], asset["digest"]) == expected[name], "Unverified release asset: " + name)
        seen.add(name)
    return set(expected) - seen


def main():
    revision, run_id = os.environ["REV"], os.environ["RUN"]
    require(os.environ["GITHUB_REPOSITORY"] == REPO and os.environ["GITHUB_EVENT_NAME"] == "workflow_run" and
            re.fullmatch("[0-9a-f]{40}", revision) and run_id.isdigit(), "Invalid publishing context")
    version = re.search(r"project\(NkMonitor VERSION (\d+\.\d+\.\d+) ", Path("CMakeLists.txt").read_text()).group(1)
    tag = "v" + version
    pin = Path("KOS_UI_REVISION").read_text().strip()
    require(subprocess.check_output(["git", "rev-parse", "HEAD"]).decode().strip() == revision, "Wrong checkout")
    run = api("actions/runs/" + run_id)
    require(run["path"] == ".github/workflows/native.yml" and run["conclusion"] == "success"
            and run["head_repository"]["full_name"] == REPO and run["event"] == "push"
            and run["head_sha"] == revision and run["head_branch"] == "main"
            and run["head_commit"]["message"].splitlines()[0] == "Release NkMonitor " + tag, "Wrong source run")
    check_jobs(api("actions/runs/" + run_id + "/jobs?per_page=100")["jobs"], version)
    expected = prepare(Path("inputs"), Path("dist"), version, revision, pin)
    notes = Path("packaging/releases/" + tag + ".md").read_text().strip()
    notes += "\n\n[Source commit](https://github.com/" + REPO + "/commit/" + revision + ")"
    notes += " · [Native tests](" + run["html_url"] + ")"
    check_main(revision, tag)
    matches = [r for r in api("releases?per_page=100") if r["tag_name"] == tag]
    require(len(matches) <= 1, "Multiple matching drafts")
    release = matches[0] if matches else api("releases", "POST", {
        "tag_name": tag, "target_commitish": revision, "name": "NkMonitor " + tag + " · Native Linux",
        "draft": True, "prerelease": False, "body": notes})
    missing = check_release(release, tag, revision, notes, expected, True)
    endpoint = "releases/" + str(release["id"])
    print("Verified draft", release["id"], revision, flush=True)
    if missing:
        # Allow GitHub's tag lookup for new drafts to become consistent.
        for delay in (1, 2, 4, 8, 16):
            time.sleep(delay)
            if any(r["id"] == release["id"] for r in api("releases?per_page=100")):
                break
        else:
            raise RuntimeError("Draft not visible")
        gh("release", "upload", tag, "--repo", REPO, *("dist/" + name for name in sorted(missing)))
    for delay in (1, 2, 4, 8, 16):
        time.sleep(delay)
        if not check_release(api(endpoint), tag, revision, notes, expected, True):
            break
    else:
        raise RuntimeError("Unverified draft, leaving unpublished")
    check_main(revision, tag)
    public = api(endpoint, "PATCH", {"draft": False, "make_latest": "true"})
    require(not check_release(public, tag, revision, notes, expected, False), "Incomplete release")
    require(api("git/ref/tags/" + tag)["object"]["sha"] == revision, "Incorrect public tag")
    print(public["html_url"], len(expected), "verified assets")


if __name__ == "__main__":
    main()
