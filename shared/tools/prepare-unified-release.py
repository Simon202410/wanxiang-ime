#!/usr/bin/env python3
"""Assemble one release from two tested platforms and identify meaningful changes."""
import argparse
import hashlib
import html
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

VERSION = re.compile(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)")
SHA = re.compile(r"[0-9a-f]{40}")
HASH = re.compile(r"[0-9a-f]{64}")
PLATFORMS = ("android", "windows")
VERSIONS = "platforms/android/build-logic/convention/src/main/kotlin/Versions.kt"
LOCK = "shared/manifests/windows-evo-sdk.json"
COMMON = {"platforms/android/tools/bundle-wanxiang-scheme.py",
          "platforms/android/native/wanxiang-scheme.json"}
MOBILE_ONLY = {f"wanxiang_{n}key.schema.yaml" for n in (9, 14, 17, 18)}


def run(*args):
    return subprocess.check_output(args, encoding="utf-8").strip()


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def version_tuple(version):
    if not VERSION.fullmatch(version):
        raise ValueError(f"Invalid release version: {version}")
    return tuple(map(int, version.split(".")))


def sources(lock):
    result = {}
    for key, repo in (("core", "amzxyz/librime-evo"),
                      ("lua", "amzxyz/librime-evo-lua"),
                      ("octagram", "amzxyz/librime-evo-octagram")):
        prefix = "" if key == "core" else key + "_"
        if lock[prefix + "repository"] != repo or not SHA.fullmatch(lock[prefix + "commit"]):
            raise ValueError("Invalid locked " + key + " source")
        result[key] = lock[prefix + "commit"]
    scheme = lock["scheme"]
    if (scheme["repository"] != "amzxyz/rime-wanxiang"
            or scheme["ref"] != "rime-wanxiang-for-librime-evo"
            or not SHA.fullmatch(scheme["commit"])):
        raise ValueError("Invalid locked scheme source")
    result["scheme"] = scheme["commit"]
    return result


def affected(path):
    if path in COMMON:
        return set(PLATFORMS)
    if path == LOCK:
        return {"windows"}  # Common source SHAs are tracked separately below.
    if path.endswith((".md", ".mdx")) or "/docs/" in path:
        return set()
    if path == "platforms/android/native/evo-release.lock.json":
        return set()  # Generated during the formal build, not a source input.
    if path.startswith("platforms/android/"):
        return {"android"}
    if path.startswith("platforms/windows/"):
        return {"windows"}
    if path.startswith("shared/common/"):
        return set(PLATFORMS)
    if path.startswith("shared/android/") or path == ".github/workflows/android-release.yml":
        return {"android"}
    if path.startswith("shared/windows/") or path == ".github/workflows/windows-build.yml":
        return {"windows"}
    if path.startswith("shared/tools/") and not path.endswith(("prepare-unified-release.py", "test_unified_release.py", "import-weasel.sh")):
        return set(PLATFORMS)
    return set()


def normalize_version(source):
    # A release-only version bump must not trigger an Android update reminder.
    return re.sub(r'(?m)(const val baseVersionName\s*=\s*")[^"]+(")',
                  r'\g<1>RELEASE\2', source)


def fingerprints(target, lock):
    common = sources(lock)
    items = {p: [json.dumps(common, sort_keys=True)] for p in PLATFORMS}
    for line in run("git", "ls-tree", "-r", "-z", target).split("\0"):
        if not line:
            continue
        meta, path = line.split("\t", 1)
        platforms = affected(path)
        if not platforms:
            continue
        if path == VERSIONS:
            normalized = normalize_version(run("git", "show", f"{target}:{path}"))
            meta = hashlib.sha256(normalized.encode()).hexdigest()
        for platform in platforms:
            items[platform].append(path + "\0" + meta)
    return {p: hashlib.sha256("\n".join(sorted(entries)).encode()).hexdigest()
            for p, entries in items.items()}


def change_status(version, current, previous=None):
    result = {}
    for platform in PLATFORMS:
        old = previous.get(platform) if previous else None
        if old is not None:
            if not HASH.fullmatch(old["source_fingerprint"]):
                raise ValueError("Invalid previous fingerprint")
            if version_tuple(old["last_changed_version"]) > version_tuple(previous["version"]):
                raise ValueError("Invalid previous last_changed_version")
        changed = old is None or old["source_fingerprint"] != current[platform]
        result[platform] = {
            "changed": changed,
            "last_changed_version": version if changed else old["last_changed_version"],
            "source_fingerprint": current[platform],
        }
    return result


def previous_release(repository, tag, target):
    published = set(run("gh", "api", "--paginate", f"repos/{repository}/releases?per_page=100",
                        "--jq", '.[] | select(.draft == false and .prerelease == false) | .tag_name').splitlines())
    reachable = set(run("git", "tag", "--merged", target).splitlines())
    comparable = {t for t in published if t.startswith("v") and VERSION.fullmatch(t[1:])}
    if any(version_tuple(t[1:]) >= version_tuple(tag[1:]) for t in comparable):
        raise ValueError("Refusing to publish a non-increasing release version")
    candidates = [t for t in comparable & reachable
                  if version_tuple(t[1:]) < version_tuple(tag[1:])]
    prior = max(candidates, key=lambda t: version_tuple(t[1:]), default=None)
    if prior is None:
        return None, None
    names = run("gh", "release", "view", prior, "--repo", repository,
                "--json", "assets", "--jq", ".assets[].name").splitlines()
    if "release-manifest.json" not in names:
        return prior, None  # First unified release: both platforms have changes.
    with tempfile.TemporaryDirectory() as tmp:
        run("gh", "release", "download", prior, "--repo", repository,
            "--pattern", "release-manifest.json", "--dir", tmp)
        manifest = read(Path(tmp) / "release-manifest.json")
    if manifest["version"] != prior[1:] or manifest.get("schema_version") != 1:
        raise ValueError("Previous release manifest does not match its tag")
    if any(p not in manifest for p in PLATFORMS):
        raise ValueError("Previous release manifest is incomplete")
    return prior, manifest


def notes(repository, tag, target, previous_tag, manifest):
    base = f"https://github.com/{repository}"
    grouped = {p: [] for p in PLATFORMS}
    revision = f"refs/tags/{previous_tag}..{target}" if previous_tag else target
    for row in run("git", "log", "--no-merges", "--format=%H%x09%s", "--max-count=120", revision).splitlines():
        commit, _, subject = row.partition("\t")
        files = run("git", "diff-tree", "--root", "--no-commit-id", "--name-only", "-r", commit).splitlines()
        if not files or all(f in {VERSIONS, "version.txt", "CHANGELOG.md", ".release-please-manifest.json"} for f in files):
            continue
        platforms = set().union(*(affected(f) for f in files))
        if LOCK in files:
            platforms.update(PLATFORMS)
        title = html.escape(subject, quote=False).replace("@", "&#64;")
        for p in platforms:
            grouped[p].append(f"- {title} ([{commit[:8]}]({base}/commit/{commit}))")
    rows = [f"## 万象拼音 {manifest['version']}", "", "统一滚动发行版本；以下按平台列出实际变更。", ""]
    for platform in PLATFORMS:
        state = manifest[platform]
        rows += [f"### {'Android' if platform == 'android' else 'Windows'}", ""]
        if state["changed"]:
            rows += grouped[platform][:25] or ["- 内核、方案或构建资源有变化。"]
            if len(grouped[platform]) > 25:
                rows += ["- 其余改动见完整提交记录。"]
        else:
            rows += ["本平台无功能或资源变更，仅同步发行版本号，无需为本次发行升级。"]
        rows += [""]
    rows += ["### 内核与方案来源", ""]
    repos = {"core": "librime-evo", "lua": "librime-evo-lua", "octagram": "librime-evo-octagram", "scheme": "rime-wanxiang"}
    for key, repo in repos.items():
        sha = manifest["sources"][key]
        rows += [f"- [{repo} {sha[:8]}](https://github.com/amzxyz/{repo}/commit/{sha})"]
    rows += [""]
    if previous_tag:
        rows += [f"[完整提交记录]({base}/compare/{previous_tag}...{tag})", ""]
    for platform in PLATFORMS:
        rows += [f"<!-- wanxiang-ime-{platform}-last-changed: v{manifest[platform]['last_changed_version']} -->"]
    return "\n".join(rows) + "\n"


def verify_checksums(directory, packages):
    lines = (directory / "SHA256SUMS.txt").read_text(encoding="utf-8-sig").splitlines()
    expected = {}
    for line in lines:
        value, name = line.strip().split(maxsplit=1)
        if not HASH.fullmatch(value) or name in expected:
            raise ValueError("Invalid package checksum file")
        expected[name] = value
    actual = {p.name: digest(p) for p in packages}
    if expected != actual:
        raise ValueError(f"Package checksum mismatch: {directory}")


def assemble(args):
    version = args.tag.removeprefix("v")
    version_tuple(version)
    if args.tag != "v" + version or not SHA.fullmatch(args.source):
        raise ValueError("Invalid release target")
    if run("git", "rev-parse", "HEAD") != args.source or run("git", "rev-parse", f"refs/tags/{args.tag}^{{commit}}") != args.source:
        raise ValueError("Release checkout differs from tag")
    if Path("version.txt").read_text().strip() != version:
        raise ValueError("Release version differs from root version.txt")
    lock = read(Path(LOCK))
    common = sources(lock)
    if (args.android / "version.txt").read_text().strip() != version:
        raise ValueError("Android build version mismatch")
    android_lock = read(args.android / "evo-release.lock.json")
    for key, prefix in (("core", ""), ("lua", "lua_"), ("octagram", "octagram_")):
        if android_lock[prefix + "commit"] != common[key] or android_lock[prefix + "repository"] != lock[prefix + "repository"]:
            raise ValueError("Android EVO snapshot mismatch: " + key)
    receipt = read(args.windows / "evo-sdk-receipt.json")
    if (receipt["repository"] != lock["repository"] or receipt["engine_commit"] != common["core"]
            or receipt["lua_commit"] != common["lua"] or receipt["octagram_commit"] != common["octagram"]
            or receipt["archives"] != {a["arch"]: a["sha256"] for a in lock["assets"]}):
        raise ValueError("Windows EVO snapshot mismatch")
    mobile = read(args.android / "wanxiang-scheme-manifest.json")
    desktop = read(args.windows / "wanxiang-scheme-manifest.json")
    for scheme in (mobile, desktop):
        if (scheme["commit"] != common["scheme"] or scheme["repository"] != lock["scheme"]["repository"]
                or scheme["branch"] != lock["scheme"]["ref"]):
            raise ValueError("Packaged scheme source mismatch")
    if desktop["file_hashes"] != {p: h for p, h in mobile["file_hashes"].items() if p not in MOBILE_ONLY}:
        raise ValueError("Windows and Android have inconsistent shared scheme bytes")
    apks = sorted(args.android.glob("*.apk"))
    expected_apks = {f"wanxiang-{version}-{abi}.apk" for abi in ("arm64-v8a", "x86_64")}
    if {p.name for p in apks} != expected_apks:
        raise ValueError("Incomplete Android package set or version mismatch")
    installers = list(args.windows.glob("*.exe"))
    expected = f"wanxiang-ime-windows-{version}-installer.exe"
    if len(installers) != 1 or installers[0].name != expected:
        raise ValueError(f"Expected one Windows installer named {expected}")
    verify_checksums(args.android, apks)
    verify_checksums(args.windows, installers)
    prior_tag, previous = previous_release(args.repository, args.tag, args.source)
    manifest = {"schema_version": 1, "version": version, "source_commit": args.source,
                "sources": common, **change_status(version, fingerprints(args.source, lock), previous)}
    args.output.mkdir(parents=True, exist_ok=True)
    packages = []
    for apk in apks:
        dest = args.output / apk.name
        shutil.copyfile(apk, dest)
        packages.append(dest)
    installer = args.output / f"wanxiang-ime-windows-{version}-installer.exe"
    shutil.copyfile(installers[0], installer)
    packages.append(installer)
    for name in ("evo-release.lock.json", "wanxiang-scheme-manifest.json"):
        shutil.copyfile(args.android / name, args.output / name)
    for name in ("evo-sdk-receipt.json", "evo-version-info.txt"):
        shutil.copyfile(args.windows / name, args.output / name)
    shutil.copyfile(args.windows / "wanxiang-scheme-manifest.json", args.output / "windows-scheme-manifest.json")
    manifest["packages"] = {p.name: {"sha256": digest(p), "size": p.stat().st_size} for p in packages}
    (args.output / "SHA256SUMS.txt").write_text(
        "".join(f"{manifest['packages'][p.name]['sha256']}  {p.name}\n" for p in packages), encoding="utf-8")
    (args.output / "release-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    args.notes.write_text(notes(args.repository, args.tag, args.source, prior_tag, manifest), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--source", required=True)
    parser.add_argument("--repository", required=True)
    for name in ("android", "windows", "output", "notes"):
        parser.add_argument("--" + name, required=True, type=Path)
    assemble(parser.parse_args())
