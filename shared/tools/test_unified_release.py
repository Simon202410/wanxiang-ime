import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("unified_release", Path(__file__).with_name("prepare-unified-release.py"))
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)


class UnifiedReleaseTest(unittest.TestCase):
    def test_windows_only_change_keeps_android_revision(self):
        before = {"version": "0.1.23", **release.change_status("0.1.23", {"android": "a"*64, "windows": "b"*64})}
        result = release.change_status("0.1.24", {"android": "a"*64, "windows": "c"*64}, before)
        self.assertFalse(result["android"]["changed"])
        self.assertEqual(result["android"]["last_changed_version"], "0.1.23")
        self.assertTrue(result["windows"]["changed"])
        self.assertEqual(result["windows"]["last_changed_version"], "0.1.24")

    def test_android_only_change_keeps_windows_revision(self):
        before = {"version": "0.1.24", **release.change_status("0.1.24", {"android": "a"*64, "windows": "b"*64})}
        result = release.change_status("0.2.0", {"android": "c"*64, "windows": "b"*64}, before)
        self.assertTrue(result["android"]["changed"])
        self.assertFalse(result["windows"]["changed"])
        self.assertEqual(result["windows"]["last_changed_version"], "0.1.24")

    def test_release_metadata_does_not_count_as_product_change(self):
        self.assertEqual(release.affected("version.txt"), set())
        self.assertEqual(release.affected("CHANGELOG.md"), set())
        self.assertEqual(release.affected("platforms/windows/WeaselTSF/Composition.cpp"), {"windows"})
        for path in ("shared/tools/bundle-wanxiang-scheme.py",
                     "shared/tools/test_bundle_wanxiang_scheme.py",
                     "shared/manifests/wanxiang-scheme.json"):
            self.assertEqual(release.affected(path), {"android", "windows"})
        self.assertEqual(release.affected("platforms/android/build-logic/convention/src/main/kotlin/Versions.kt"), {"android"})

    def test_first_unified_release_marks_both_platforms(self):
        result = release.change_status("0.1.23", {"android": "a"*64, "windows": "b"*64})
        self.assertTrue(all(result[p]["changed"] for p in release.PLATFORMS))

    def test_shared_source_changes_invalidate_both_platforms(self):
        lock = {
            "repository": "amzxyz/librime-evo", "commit": "1"*40,
            "lua_repository": "amzxyz/librime-evo-lua", "lua_commit": "2"*40,
            "octagram_repository": "amzxyz/librime-evo-octagram", "octagram_commit": "3"*40,
            "scheme": {"repository": "amzxyz/rime-wanxiang",
                       "ref": "rime-wanxiang-for-librime-evo", "commit": "4"*40},
        }
        with patch.object(release, "run", return_value=""):
            before = release.fingerprints("HEAD", lock)
            lock["lua_commit"] = "5"*40
            after = release.fingerprints("HEAD", lock)
        self.assertTrue(all(before[p] != after[p] for p in release.PLATFORMS))

    def test_version_only_tree_change_keeps_platform_fingerprints(self):
        lock = {
            "repository": "amzxyz/librime-evo", "commit": "1"*40,
            "lua_repository": "amzxyz/librime-evo-lua", "lua_commit": "2"*40,
            "octagram_repository": "amzxyz/librime-evo-octagram", "octagram_commit": "3"*40,
            "scheme": {"repository": "amzxyz/rime-wanxiang",
                       "ref": "rime-wanxiang-for-librime-evo", "commit": "4"*40},
        }
        common = "100644 blob " + "5"*40 + "\tplatforms/android/app/build.gradle.kts\0"
        with patch.object(release, "run", return_value=common + "100644 blob " + "6"*40 + "\tversion.txt\0"):
            before = release.fingerprints("HEAD", lock)
        with patch.object(release, "run", return_value=common + "100644 blob " + "7"*40 + "\tversion.txt\0"):
            self.assertEqual(before, release.fingerprints("HEAD", lock))
