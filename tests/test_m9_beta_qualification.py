"""Exercise actual CMake profile validation without a Windows SDK or paid runner."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(shutil.which("cmake"), "CMake 3.22+ required")
class M9BetaQualification(unittest.TestCase):
    def invoke(self, *args, pointer_bytes=8, architecture="x64", field=None, public=None):
        with tempfile.TemporaryDirectory() as temp:
            script = Path(temp) / "check.cmake"
            validator = (ROOT / "cmake/M9BetaQualification.cmake").as_posix()
            script.write_text(
                'cmake_minimum_required(VERSION 3.22)\n'
                'set(WIN32 ON)\n'
                f'set(CMAKE_SIZEOF_VOID_P {pointer_bytes})\n'
                f'set(CMAKE_GENERATOR_PLATFORM "{architecture}")\n'
                f'include("{validator}")\n'
                'set(ARMIX_BUILD_SOURCE_SHA "$ENV{M9_TEST_SOURCE}")\n'
                'armix_check_m9_beta_qualification()\n'
                'message(STATUS "M9_QUALIFICATION_PROFILE_PASS")\n', encoding="utf-8")
            env = dict(os.environ)
            env.pop("FIELD_PREVIEW", None)
            for key in ("GITHUB_ACTIONS", "GITHUB_EVENT_NAME", "GITHUB_REPOSITORY",
                        "GITHUB_REF", "GITHUB_WORKFLOW_REF", "GITHUB_SHA", "M9_TEST_SOURCE"):
                env.pop(key, None)
            env.update(public or {})
            if field is not None:
                env["FIELD_PREVIEW"] = field
            result = subprocess.run(
                ["cmake", "-C", str(ROOT / "cmake/M9BetaQualificationCache.cmake"),
                 *args, "-P", str(script)], env=env, text=True, capture_output=True, check=False)
            return result.returncode, result.stdout + result.stderr

    def test_fixed_private_windows_x64_profile(self):
        status, output = self.invoke()
        self.assertEqual(status, 0, output)
        self.assertIn("M9_QUALIFICATION_PROFILE_PASS", output)

    def test_no_tagged_release_or_field_leakage(self):
        for args, env in [
            (("-DARMIX_RELEASE_TAG=v0.5.0-beta.1",), {}),
            (("-DARMIX_RELEASE_TAG=v0.5.0-alpha.99",), {}),
            ((), {"field": "true"}), ((), {"field": "1"}),
        ]:
            with self.subTest(args=args, env=env):
                status, output = self.invoke(*args, **env)
                self.assertNotEqual(status, 0, output)
                self.assertRegex(output, "exact official Windows publisher|cannot use ARMIX_RELEASE_TAG or FIELD_PREVIEW")

    def test_public_exact_context_only_and_no_field_preview(self):
        ref = "refs/heads/releases/alpha/v0.5.0-beta.1"
        env = {
            "GITHUB_ACTIONS": "true", "GITHUB_EVENT_NAME": "workflow_dispatch",
            "GITHUB_REPOSITORY": "masarray/arsonmix", "GITHUB_REF": ref,
            "GITHUB_WORKFLOW_REF": f"masarray/arsonmix/.github/workflows/alpha-preview-publish.yml@{ref}",
            "GITHUB_SHA": "a" * 40, "M9_TEST_SOURCE": "a" * 40,
        }
        tag = "-DARMIX_RELEASE_TAG=v0.5.0-beta.1"
        status, output = self.invoke(tag, public=env)
        self.assertEqual(status, 0, output)
        for key in env:
            with self.subTest(key=key):
                status, output = self.invoke(tag, public={**env, key: "b"})
                self.assertNotEqual(status, 0, output)
        for additional in [("-DARMIX_NATIVE_KEYCONTROL_CANDIDATE=ON",),
                           ("-DARMIX_NATIVE_ANTIVALS_CANDIDATE=OFF",)]:
            status, output = self.invoke(tag, *additional, public=env)
            self.assertNotEqual(status, 0, output)
        status, output = self.invoke(tag, public=env, field="true")
        self.assertNotEqual(status, 0, output)

    def test_no_private_fx_or_extra_research(self):
        for flag in ("ARMIX_NATIVE_LIMITER_CANDIDATE",
                     "ARMIX_NATIVE_ENHANCER_CANDIDATE",
                     "ARMIX_NATIVE_KEYCONTROL_CANDIDATE",
                     "ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH",
                     "ARMIX_NATIVE_FUTURE_PRIVATE_CANDIDATE"):
            with self.subTest(flag=flag):
                status, output = self.invoke(f"-D{flag}:BOOL=ON")
                self.assertNotEqual(status, 0, output)
                self.assertIn(flag, output)

    def test_cannot_drop_requested_fx_or_accepted_render_profile(self):
        for flag in ("ARMIX_NATIVE_ANTIVALS_CANDIDATE", "ARMIX_NATIVE_HARMONY_V2_CANDIDATE",
                     "ARMIX_SONKU_NATIVE_GUI_PILOT", "ARMIX_SONKU_APPROVED_P99_MAIN",
                     "ARMIX_IMMERSIB_RELEASE_CANDIDATE", "ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH",
                     "ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH"):
            with self.subTest(flag=flag):
                status, output = self.invoke(f"-D{flag}:BOOL=OFF")
                self.assertNotEqual(status, 0, output)
                self.assertIn(f"{flag}=ON", output)

    def test_refuses_arm64_and_x86(self):
        for args in ({"architecture": "ARM64"},
                     {"architecture": "Win32", "pointer_bytes": 4}):
            with self.subTest(args=args):
                status, output = self.invoke(**args)
                self.assertNotEqual(status, 0, output)
                self.assertIn("requires Windows x64", output)


if __name__ == "__main__":
    unittest.main()
