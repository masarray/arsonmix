# SPDX-License-Identifier: AGPL-3.0-only
"""Regression: FAT must fail when a successful generic build omits ImmerSIB."""
import io
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from contextlib import redirect_stdout, redirect_stderr

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from verify_windows_spatial_fx_packaging import (  # noqa: E402
    FLAGS, NATIVE_CATALOG_MARKERS, PNG_MAGIC, SCENES, main,
    require_spatial_products, require_rappson_product, rappson_configured, RAPPSON_FLAG, RAPPSON_MARKERS,
    ALL_NATIVE_FLAGS, ALL_NATIVE_CATALOG, SONKU_NATIVE_EDITOR_MARKERS, require_all_native_fx,
    require_native_rc_version, require_dynamic_eq_field, DYNAMIC_EQ_FLAG,
    DYNAMIC_EQ_MARKERS, DYNAMIC_EQ_DESCRIPTOR_MARKERS,
)


class WindowsSpatialFxArtifactGate(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cache = ("\n".join(f"{flag}:BOOL=ON" for flag in FLAGS) + "\n").encode()
        cls.scenes = {
            name: PNG_MAGIC + (name + "::").encode() * 10
            for name in SCENES
        }
        cls.valid_exe = (
            b"MZ" + b"\0" * (4 * 1024 * 1024)
            + b"armix.builtin.imersip.v1"
            + b"".join(marker + b"\0" for marker in NATIVE_CATALOG_MARKERS)
            + b"".join(cls.scenes.values())
        )

    def test_versioned_native_rc_packaging_accepts_only_exact_supported_cache(self):
        def row(version):
            return f"ARMIX_NATIVE_WINDOWS_RC_APP_VERSION:INTERNAL={version}\n".encode()
        for minor in (*range(7, 17), 18, 19, 20):
            version = f"0.5.0-beta.{minor}"
            require_native_rc_version(row(version), version)
        for cache, version in ((row("0.5.0-beta.11"), "0.5.0-beta.12"),
                               (row("0.5.0-beta.17"), "0.5.0-beta.17"),
                               (row("0.5.0-beta.18"), "0.5.0-beta.19"),
                               (row("0.5.0-beta.21"), "0.5.0-beta.21"),
                               (row("0.5.0-beta.19"), "0.5.0-beta.20"),
                               (row("0.5.0-beta.12") * 2, "0.5.0-beta.12"),
                               (row("0.5.0-beta.12") + row("0.5.0-beta.11"), "0.5.0-beta.12"),
                               (b"", "0.5.0-beta.12")):
            with self.subTest(version=version), self.assertRaisesRegex(ValueError, "NATIVE_RC_APP_VERSION_MISMATCH"):
                require_native_rc_version(cache, version)

    def test_dynamic_eq_recipe_reference_is_not_a_compiled_private_descriptor(self):
        # Public RC retains an optional recipe catalog ID, but not the gated
        # processor registration. Reject every compiled descriptor token.
        identity = DYNAMIC_EQ_MARKERS[0]
        off = f"{DYNAMIC_EQ_FLAG}:BOOL=OFF\n".encode()
        on = f"{DYNAMIC_EQ_FLAG}:BOOL=ON\n".encode()
        exe = self.valid_exe + identity
        for cache in (b"", off):
            self.assertFalse(require_dynamic_eq_field(cache, exe, required=False))
            with self.assertRaisesRegex(ValueError, "FIELD_FEATURE_DISABLED"):
                require_dynamic_eq_field(cache, exe, required=True)
            for marker in DYNAMIC_EQ_DESCRIPTOR_MARKERS:
                with self.subTest(marker=marker), self.assertRaisesRegex(
                        ValueError, "NATIVE_CATALOG_WITHOUT_CONFIGURED_FEATURE"):
                    require_dynamic_eq_field(cache, exe + marker, required=False)
        full = exe + b"".join(DYNAMIC_EQ_DESCRIPTOR_MARKERS)
        self.assertTrue(require_dynamic_eq_field(on, full, required=True))
        for marker in DYNAMIC_EQ_MARKERS:
            with self.subTest(marker=marker), self.assertRaisesRegex(ValueError, "CATALOG_MISSING"):
                require_dynamic_eq_field(on, full.replace(marker, b"OMITTED"), required=True)
        with self.assertRaisesRegex(ValueError, "CONFIG_AMBIGUOUS"):
            require_dynamic_eq_field(on + off, full, required=False)

    def test_integrated_field_rejects_each_missing_fx_and_editor(self):
        cache = ("\n".join(f"{flag}:BOOL=ON" for flag in ALL_NATIVE_FLAGS) + "\n").encode()
        markers = tuple(f"NATIVE_{v}_PREPARE_EXCEPTION".encode() for v in ALL_NATIVE_CATALOG.values())
        compiled = b"\0".join(markers + SONKU_NATIVE_EDITOR_MARKERS)
        self.assertEqual(require_all_native_fx(cache, compiled), list(ALL_NATIVE_CATALOG))
        for marker in markers + SONKU_NATIVE_EDITOR_MARKERS:
            with self.subTest(marker=marker), self.assertRaisesRegex(ValueError, "FIELD_"):
                require_all_native_fx(cache, compiled.replace(marker, b"OMITTED"))
        for flag in ALL_NATIVE_FLAGS:
            enabled = f"{flag}:BOOL=ON".encode()
            with self.subTest(flag=flag), self.assertRaisesRegex(ValueError, "FLAG_MISSING"):
                require_all_native_fx(cache.replace(enabled, b"OMITTED"), compiled)

    def test_catalog_flag_and_all_six_real_embedded_scenes_are_required(self):
        evidence = require_spatial_products(self.cache, self.valid_exe, self.scenes)
        self.assertEqual(evidence["catalogId"], "armix.builtin.imersip.v1")
        self.assertEqual(evidence["sceneCount"], "6")

    def test_original_fat_default_off_is_rejected_despite_generic_100_ctests(self):
        cache = self.cache.replace(
            b"ARMIX_IMMERSIB_RELEASE_CANDIDATE:BOOL=ON",
            b"ARMIX_IMMERSIB_RELEASE_CANDIDATE:BOOL=OFF",
        )
        with self.assertRaisesRegex(ValueError, "SPATIAL_FEATURE_DISABLED"):
            require_spatial_products(cache, self.valid_exe, self.scenes)

    def test_both_public_release_flags_must_match_exact_cache_values(self):
        cache = self.cache.replace(b"ARMIX_SONKU_APPROVED_P99_MAIN:BOOL=ON",
                                   b"ARMIX_SONKU_APPROVED_P99_MAIN:BOOL=OFF")
        with self.assertRaisesRegex(ValueError, "SPATIAL_FEATURE_DISABLED"):
            require_spatial_products(cache, self.valid_exe, self.scenes)
        with self.assertRaisesRegex(ValueError, "SPATIAL_FEATURE_DISABLED"):
            require_spatial_products(self.cache + b"ARMIX_IMMERSIB_RELEASE_CANDIDATE:BOOL=OFF\n",
                                     self.valid_exe, self.scenes)

    def test_stale_gui_without_native_descriptors_fails_even_if_flags_are_on(self):
        for marker in NATIVE_CATALOG_MARKERS:
            with self.subTest(marker=marker):
                damaged = self.valid_exe.replace(marker, b"REMOVED_FOR_TEST")
                with self.assertRaisesRegex(ValueError, "SPATIAL_NATIVE_CATALOG_NOT_EMBEDDED"):
                    require_spatial_products(self.cache, damaged, self.scenes)

    def test_missing_compiled_juce_venue_png_fails_even_if_catalog_marker_exists(self):
        missing = self.valid_exe.replace(self.scenes["scene_velvet_cinema"],
                                         b"REMOVED_FOR_TEST")
        with self.assertRaisesRegex(ValueError, "SPATIAL_SCENE_NOT_IN_COMPILED_GUI"):
            require_spatial_products(self.cache, missing, self.scenes)

    def test_invalid_or_missing_preset_asset_fails_closed(self):
        malformed = dict(self.scenes, scene_live_concert=b"not a PNG")
        with self.assertRaisesRegex(ValueError, "SPATIAL_SCENE_INVALID_OR_MISSING"):
            require_spatial_products(self.cache, self.valid_exe, malformed)
        missing = dict(self.scenes)
        del missing["scene_royal_concert_hall"]
        with self.assertRaisesRegex(ValueError, "SPATIAL_SCENE_INVALID_OR_MISSING"):
            require_spatial_products(self.cache, self.valid_exe, missing)

    def test_not_an_executable_cannot_become_a_release_by_adding_strings(self):
        with self.assertRaisesRegex(ValueError, "SPATIAL_NOT_ACTUAL_WIN64_GUI_EXE"):
            require_spatial_products(self.cache, self.valid_exe[3:], self.scenes)
        with self.assertRaisesRegex(ValueError, "SPATIAL_NOT_ACTUAL_WIN64_GUI_EXE"):
            require_spatial_products(self.cache, b"MZtest", self.scenes)

    def test_rappson_field_requires_native_catalog_and_both_embedded_fonts(self):
        cache = self.cache + f"{RAPPSON_FLAG}:BOOL=ON\n".encode()
        fonts = (b"OTTO" + b"inter" * 300, b"OTTO" + b"doto" * 300)
        exe = self.valid_exe + b"".join(RAPPSON_MARKERS) + b"".join(fonts)
        require_rappson_product(cache, exe, fonts)
        with self.assertRaisesRegex(ValueError, "FEATURE_DISABLED"):
            require_rappson_product(self.cache, exe, fonts)
        with self.assertRaisesRegex(ValueError, "FEATURE_DISABLED"):
            require_rappson_product(cache + f"{RAPPSON_FLAG}:BOOL=OFF\n".encode(), exe, fonts)
        for marker in RAPPSON_MARKERS:
            with self.assertRaisesRegex(ValueError, "CATALOG_MISSING"):
                require_rappson_product(cache, exe.replace(marker, b""), fonts)
        for font in fonts:
            with self.assertRaisesRegex(ValueError, "FONT_MISSING"):
                require_rappson_product(cache, exe.replace(font, b""), fonts)

    def test_configured_rappson_is_attested_without_field_environment(self):
        self.assertFalse(rappson_configured(self.cache))
        self.assertFalse(rappson_configured(self.cache + f"{RAPPSON_FLAG}:BOOL=OFF\n".encode()))
        enabled = self.cache + f"{RAPPSON_FLAG}:BOOL=ON\n".encode()
        self.assertTrue(rappson_configured(enabled))
        with self.assertRaisesRegex(ValueError, "CONFIG_AMBIGUOUS"):
            rappson_configured(enabled + f"{RAPPSON_FLAG}:BOOL=OFF\n".encode())
        with tempfile.TemporaryDirectory() as folder, patch.dict("os.environ", {"FIELD_PREVIEW": ""}):
            root = Path(folder)
            (root / "build").mkdir()
            (root / "scenes").mkdir()
            cache = root / "build" / "CMakeCache.txt"
            exe = root / "app.exe"
            fonts = (root / "Inter.ttf", root / "Doto.ttf")
            for name, data in self.scenes.items():
                (root / "scenes" / (name + ".png")).write_bytes(data)
            for f in fonts:
                f.write_bytes(b"OTTO" + f.name.encode() * 300)
            args = ["--build-dir", str(root / "build"), "--exe", str(exe),
                    "--scene-dir", str(root / "scenes")]
            compiled = self.valid_exe + b"".join(RAPPSON_MARKERS) + b"".join(f.read_bytes() for f in fonts)
            with patch("verify_windows_spatial_fx_packaging.RAPPSON_FONTS", fonts):
                cache.write_bytes(enabled)
                exe.write_bytes(compiled)
                stdout = io.StringIO()
                with redirect_stdout(stdout):
                    self.assertEqual(main(args), 0)
                self.assertIn("RAPPSON_NATIVE_BINARY_PASS", stdout.getvalue())
                exe.write_bytes(compiled.replace(fonts[1].read_bytes(), b""))
                with redirect_stderr(io.StringIO()):
                    self.assertEqual(main(args), 1)
                cache.write_bytes(self.cache + f"{RAPPSON_FLAG}:BOOL=OFF\n".encode())
                exe.write_bytes(compiled)
                with redirect_stderr(io.StringIO()):
                    self.assertEqual(main(args), 1)
                exe.write_bytes(self.valid_exe)
                with redirect_stderr(io.StringIO()):
                    self.assertEqual(main(args + ["--require-rappson"]), 1)

    @patch.dict(os.environ, {"FIELD_PREVIEW": "false"})
    def test_cli_error_is_nonzero_and_success_reports_approved_identity(self):
        # This fixture represents the ordinary spatial-only profile. The
        # FIELD profile deliberately requires more products in the real PE.
        with tempfile.TemporaryDirectory() as folder, patch.dict("os.environ", {"FIELD_PREVIEW": ""}):
            root = Path(folder)
            (root / "build").mkdir()
            (root / "scenes").mkdir()
            (root / "build" / "CMakeCache.txt").write_bytes(self.cache)
            (root / "app.exe").write_bytes(self.valid_exe)
            for name, data in self.scenes.items():
                (root / "scenes" / (name + ".png")).write_bytes(data)
            args = ["--build-dir", str(root / "build"),
                    "--exe", str(root / "app.exe"),
                    "--scene-dir", str(root / "scenes")]
            stdout = io.StringIO()
            with redirect_stdout(stdout):
                self.assertEqual(main(args), 0)
            self.assertIn("WINDOWS_SPATIAL_PRODUCT_FAT_PASS", stdout.getvalue())
            with patch.dict("os.environ", {"FIELD_PREVIEW": "true"}), redirect_stderr(io.StringIO()) as field_error:
                self.assertEqual(main(args), 1)
                self.assertIn("RAPPSON_FIELD_FEATURE_DISABLED_OR_UNVERIFIED", field_error.getvalue())
            (root / "build" / "CMakeCache.txt").write_text(
                "ARMIX_IMMERSIB_RELEASE_CANDIDATE:BOOL=OFF\n")
            stderr = io.StringIO()
            with redirect_stderr(stderr):
                self.assertEqual(main(args), 1)
            self.assertIn("WINDOWS_SPATIAL_PRODUCT_FAT_REJECTED", stderr.getvalue())


if __name__ == "__main__":
    unittest.main()
