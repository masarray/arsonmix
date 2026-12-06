# SPDX-License-Identifier: AGPL-3.0-only
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "scripts"))
from verify_windows_spatial_fx_packaging import OPTIC_FLAG, OPTIC_MARKERS, require_optic_field


class OpticFieldPackaging(unittest.TestCase):
    def test_exact_feature_and_compiled_identity(self):
        cache = f"{OPTIC_FLAG}:BOOL=ON\n".encode()
        exe = b"MZ" + b"\0" * (4 * 1024 * 1024) + b"\n".join(OPTIC_MARKERS)
        self.assertTrue(require_optic_field(cache, exe, True))
        for marker in OPTIC_MARKERS:
            with self.assertRaisesRegex(ValueError, "OPTIC_FIELD_CATALOG_MISSING"):
                require_optic_field(cache, exe.replace(marker, b""), True)
        with self.assertRaisesRegex(ValueError, "OPTIC_FIELD_NOT_GUI_EXE"):
            require_optic_field(cache, b"\n".join(OPTIC_MARKERS), True)
        with self.assertRaisesRegex(ValueError, "OPTIC_CONFIG_AMBIGUOUS"):
            require_optic_field(cache + cache, exe, True)
        with self.assertRaisesRegex(ValueError, "OPTIC_FIELD_FEATURE_DISABLED"):
            require_optic_field(f"{OPTIC_FLAG}:BOOL=OFF\n".encode(), exe, True)
        with self.assertRaisesRegex(ValueError, "OPTIC_NATIVE_CATALOG_WITHOUT_CONFIGURED_FEATURE"):
            require_optic_field(b"", exe, False)
        self.assertFalse(require_optic_field(b"", b"MZ", False))
        self.assertFalse(require_optic_field(f"{OPTIC_FLAG}:BOOL=OFF\n".encode(), b"MZ", False))


if __name__ == "__main__":
    unittest.main()
