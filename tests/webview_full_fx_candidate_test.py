# SPDX-License-Identifier: AGPL-3.0-only
import pathlib
import sys
import tempfile
import subprocess
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "scripts"))
from verify_windows_spatial_fx_packaging import (
    FULL_FX_CATALOG, FULL_FX_FLAGS, WEBVIEW_EXCLUDED_FLAGS, OPTIC_FLAG, OPTIC_MARKERS,
    MULTIBAND_FLAG, MULTIBAND_MARKERS, require_multiband_field, require_webview_full_fx,
    DYNAMIC_EQ_FLAG, DYNAMIC_EQ_MARKERS, require_dynamic_eq_field,
    BENDER_FLAG, BENDER_MARKERS, require_bender_field)


class WebViewFullFxQualification(unittest.TestCase):
    def setUp(self):
        self.cache = ("\r\n".join([f"{x}:BOOL=ON" for x in FULL_FX_FLAGS] +
                                 [f"{x}:BOOL=OFF" for x in WEBVIEW_EXCLUDED_FLAGS])).encode()
        self.exe = b"WEBVIEW_AWAITING_GUI_READY SONKU_NATIVE_EDITOR_PRESENTED JUCE_SVG_PNG " + b" ".join(
            f"NATIVE_{token}_PREPARE_EXCEPTION".encode() for token in FULL_FX_CATALOG.values())

    def private_inventory(self):
        return ["Vocal Throw" if name == "Vocal Delay (legacy recall)" else name for name in FULL_FX_CATALOG]

    def test_verified_fx_list(self):
        self.assertEqual(require_webview_full_fx(self.cache, self.exe), list(FULL_FX_CATALOG))
        self.assertEqual(len(FULL_FX_CATALOG), 21)

    def test_cache_init_matches_binary_admission(self):
        profile = pathlib.Path(__file__).resolve().parents[1] / "cmake/WebViewFullFxQualificationCache.cmake"
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            (root / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.15)\nproject(WebViewProfile NONE)\n",
                encoding="utf-8")
            subprocess.run(["cmake", "-S", str(root), "-B", str(root / "build"),
                            "-C", str(profile)], check=True, capture_output=True)
            cache = (root / "build/CMakeCache.txt").read_bytes()
            self.assertIn(b"BUILD_TESTING:BOOL=ON", cache)
            self.assertEqual(len(require_webview_full_fx(cache, self.exe)), 21)

    def test_private_field_requires_voice_changer_and_keeps_public_inventory(self):
        cache = self.cache + f"\r\n{OPTIC_FLAG}:BOOL=ON".encode()
        exe = b"MZ" + self.exe + b" ".join(OPTIC_MARKERS) + b"\x00" * (4 * 1024 * 1024)
        self.assertEqual(require_webview_full_fx(cache, exe, private_field=True),
                         self.private_inventory() + ["Voice Changer"])
        with self.assertRaisesRegex(ValueError, "PUBLIC_PRIVATE_FX_FORBIDDEN"):
            require_webview_full_fx(cache, exe)
        with self.assertRaisesRegex(ValueError, "OPTIC_FIELD_FEATURE_DISABLED"):
            require_webview_full_fx(self.cache, exe, private_field=True)
        for marker in OPTIC_MARKERS:
            with self.subTest(marker=marker), self.assertRaisesRegex(ValueError, "OPTIC_FIELD_CATALOG_MISSING"):
                require_webview_full_fx(cache, exe.replace(marker, b""), private_field=True)
        with self.assertRaisesRegex(ValueError, "OPTIC_CONFIG_AMBIGUOUS"):
            require_webview_full_fx(cache + f"\r\n{OPTIC_FLAG}:BOOL=OFF".encode(),
                                   exe, private_field=True)

    def test_multiband_extends_private_inventory_only(self):
        cache = self.cache + f"\r\n{OPTIC_FLAG}:BOOL=ON\r\n{MULTIBAND_FLAG}:BOOL=ON".encode()
        exe = b"MZ" + self.exe + b" ".join(OPTIC_MARKERS + MULTIBAND_MARKERS) + b"\x00" * (4 * 1024 * 1024)
        self.assertEqual(require_webview_full_fx(cache, exe, private_field=True),
                         self.private_inventory() + ["Voice Changer", "Multiband Dynamics"])
        with self.assertRaisesRegex(ValueError, "PUBLIC_PRIVATE_FX_FORBIDDEN"):
            require_webview_full_fx(cache, exe)
        with self.assertRaisesRegex(ValueError, "MULTIBAND_FIELD_FEATURE_DISABLED"):
            require_multiband_field(self.cache, exe, required=True)
        with self.assertRaisesRegex(ValueError, "MULTIBAND_CONFIG_AMBIGUOUS"):
            require_multiband_field(cache + f"\r\n{MULTIBAND_FLAG}:BOOL=OFF".encode(), exe, required=True)
        for marker in MULTIBAND_MARKERS:
            with self.subTest(marker=marker), self.assertRaisesRegex(ValueError, "MULTIBAND_FIELD_CATALOG_MISSING"):
                require_multiband_field(cache, exe.replace(marker, b""), required=True)

    def test_dynamic_eq_extends_private_inventory_only(self):
        cache = self.cache + f"\r\n{OPTIC_FLAG}:BOOL=ON\r\n{DYNAMIC_EQ_FLAG}:BOOL=ON".encode()
        exe = b"MZ" + self.exe + b" ".join(OPTIC_MARKERS + DYNAMIC_EQ_MARKERS) + b"\x00" * (4 * 1024 * 1024)
        self.assertEqual(require_webview_full_fx(cache, exe, private_field=True),
                         self.private_inventory() + ["Voice Changer", "Dynamic EQ"])
        with self.assertRaisesRegex(ValueError, "PUBLIC_PRIVATE_FX_FORBIDDEN"):
            require_webview_full_fx(cache, exe)
        with self.assertRaisesRegex(ValueError, "DYNAMIC_EQ_FIELD_FEATURE_DISABLED"):
            require_dynamic_eq_field(self.cache, exe, required=True)
        with self.assertRaisesRegex(ValueError, "DYNAMIC_EQ_CONFIG_AMBIGUOUS"):
            require_dynamic_eq_field(cache + f"\r\n{DYNAMIC_EQ_FLAG}:BOOL=OFF".encode(), exe, required=True)
        for marker in DYNAMIC_EQ_MARKERS:
            with self.subTest(marker=marker), self.assertRaisesRegex(ValueError, "DYNAMIC_EQ_FIELD_CATALOG_MISSING"):
                require_dynamic_eq_field(cache, exe.replace(marker, b""), required=True)

    def test_integrated_field_has_all_new_native_fx(self):
        cache = self.cache + f"\r\n{OPTIC_FLAG}:BOOL=ON\r\n{MULTIBAND_FLAG}:BOOL=ON\r\n{DYNAMIC_EQ_FLAG}:BOOL=ON\r\n{BENDER_FLAG}:BOOL=ON".encode()
        exe = b"MZ" + self.exe + b" ".join(OPTIC_MARKERS + MULTIBAND_MARKERS + DYNAMIC_EQ_MARKERS + BENDER_MARKERS) + b"\x00" * (4 * 1024 * 1024)
        effects = require_webview_full_fx(cache, exe, private_field=True)
        self.assertEqual(effects, self.private_inventory() + ["Voice Changer", "Multiband Dynamics", "Dynamic EQ", "ArSon Bender FLUX"])
        self.assertEqual(len(effects), 25)
        workflow = (pathlib.Path(__file__).resolve().parents[1] / ".github/workflows/windows-webview-full-fx-field.yml").read_text(encoding="utf-8")
        self.assertIn("$expectedCount=if ($env:FIELD_PREVIEW -ceq 'true') { 25 } else { 22 }", workflow)
        self.assertIn("DYNAMIC_EQ_FIELD_INVENTORY_MISSING", workflow)
        self.assertIn("BENDER_FIELD_INVENTORY_MISSING", workflow)
        self.assertIn("FULL_FX_PACKAGED_PICKER_MISSING", workflow)

    def test_browser_field_uses_complete_native_fx_profile_and_pinned_dependency(self):
        workflow = (pathlib.Path(__file__).resolve().parents[1] / ".github/workflows/browser-webview-field.yml").read_text(encoding="utf-8")
        for required in ("cmake/WebViewIntegratedFxQualificationCache.cmake",
                         "-DARMIX_BROWSER_WORKSPACE=ON", "-DBUILD_TESTING=OFF",
                         "91fc3db70b5ba1d628a1979965f3864937f241d0",
                         "--webview-private-field --webview-full-fx-receipt",
                         "$expectedCount=25", "WEBVIEW_BROWSER_PACKAGED_PICKER_MISSING",
                         "AntiVals-LICENSE.txt", "stage_browser_workspace.py"):
            self.assertIn(required, workflow)
        self.assertLess(workflow.index("WEBVIEW_FIELD_INVENTORY_MISMATCH"),
                        workflow.index("python scripts/stage_browser_workspace.py --sdk"))
        self.assertNotIn("ARMIX_RELEASE_TAG=", workflow)

    def test_bender_cannot_be_silently_omitted_or_leak_into_public_beta2(self):
        cache = self.cache + f"\r\n{BENDER_FLAG}:BOOL=ON".encode()
        exe = b"MZ" + self.exe + b" ".join(BENDER_MARKERS) + b"\x00" * (4 * 1024 * 1024)
        self.assertTrue(require_bender_field(cache, exe, required=True))
        with self.assertRaisesRegex(ValueError, "PUBLIC_PRIVATE_FX_FORBIDDEN"):
            require_webview_full_fx(cache, exe)
        with self.assertRaisesRegex(ValueError, "BENDER_FIELD_FEATURE_DISABLED"):
            require_bender_field(self.cache, exe, required=True)
        with self.assertRaisesRegex(ValueError, "BENDER_CONFIG_AMBIGUOUS"):
            require_bender_field(cache + f"\r\n{BENDER_FLAG}:BOOL=OFF".encode(), exe, required=True)
        for marker in BENDER_MARKERS:
            with self.subTest(marker=marker), self.assertRaisesRegex(ValueError, "BENDER_FIELD_CATALOG_MISSING"):
                require_bender_field(cache, exe.replace(marker, b""), required=True)
        with self.assertRaisesRegex(ValueError, "WITHOUT_CONFIGURED_FEATURE"):
            require_bender_field(self.cache, exe, required=False)

    def test_browser_release_requires_bender_binary_and_keeps_older_profiles_separate(self):
        bender = self.cache + f"\r\n{BENDER_FLAG}:BOOL=ON".encode()
        exe = b"MZ" + self.exe + b" ".join(BENDER_MARKERS) + b"\x00" * (4 * 1024 * 1024)
        self.assertEqual(require_webview_full_fx(bender, exe, browser_beta=True, require_bender=True),
                         self.private_inventory() + ["ArSon Bender FLUX"])
        with self.assertRaisesRegex(ValueError, "BENDER_FIELD_FEATURE_DISABLED"):
            require_webview_full_fx(self.cache, self.exe, browser_beta=True, require_bender=True)
        with self.assertRaisesRegex(ValueError, "PUBLIC_PRIVATE_FX_FORBIDDEN"):
            require_webview_full_fx(bender, exe, browser_beta=True)
        with self.assertRaisesRegex(ValueError, "BENDER_RELEASE_REQUIRES_PUBLIC_BROWSER_BETA"):
            require_webview_full_fx(bender, exe, require_bender=True)
        # Checkpoint recognition alone is not an embedded native catalog.
        self.assertFalse(require_bender_field(self.cache, self.exe + BENDER_MARKERS[0], required=False))

    def test_dynamic_eq_windows_sdk_macro_collision(self):
        # rpcndr.h defines small as char in Windows SDK include chains.
        # The integrated Main.cpp includes Win32 before the native FX editor.
        header = (pathlib.Path(__file__).resolve().parents[1] /
                  "engine/builtin_fx/dynamic_eq/DynamicEqEditor.h").read_text(encoding="utf-8")
        self.assertNotRegex(header, r"\b(?:const\s+)?bool\s+small\b")
        self.assertIn("const bool compactKey=b.getWidth()<=24.f;", header)

    def test_every_missing_descriptor_fails(self):
        for name, token in FULL_FX_CATALOG.items():
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "NOT_COMPILED"):
                require_webview_full_fx(self.cache, self.exe.replace(
                    f"NATIVE_{token}_PREPARE_EXCEPTION".encode(), b""))

    def test_native_or_research_configuration_fails(self):
        for flag in WEBVIEW_EXCLUDED_FLAGS:
            with self.subTest(flag=flag), self.assertRaisesRegex(ValueError, flag):
                require_webview_full_fx(self.cache.replace(f"{flag}:BOOL=OFF".encode(),
                                                          f"{flag}:BOOL=ON".encode()), self.exe)
        with self.assertRaisesRegex(ValueError, "ARMIX_NATIVE_LIMITER_CANDIDATE"):
            require_webview_full_fx(self.cache + b"\r\nARMIX_NATIVE_LIMITER_CANDIDATE:BOOL=ON", self.exe)
        with self.assertRaisesRegex(ValueError, "DESKTOP_PROVENANCE"):
            require_webview_full_fx(self.cache, self.exe + b" NATIVE_PRIMARY_STARTUP_PASS")
        with self.assertRaisesRegex(ValueError, "DESKTOP_PROVENANCE"):
            require_webview_full_fx(self.cache, self.exe.replace(b"WEBVIEW_AWAITING_GUI_READY", b""))


if __name__ == "__main__":
    unittest.main()
