"""The packaged selector forwards the GTA VI live render / Helix image A/B switches only when set and valid (dry run)."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


INPLACE = "KYTY_GTA_LIVE_INPLACE"
PROBE = "KYTY_GTA_IMAGE_PROBE"
TRANSFER = "KYTY_HLX_COLOR_TRANSFER"
PSSR = "KYTY_NATIVE_PSSR"
TEMPORAL = "KYTY_GTA_TEMPORAL"
NAMES = {INPLACE, PROBE, TRANSFER, PSSR, TEMPORAL}


class HelixImageSelectorTest(unittest.TestCase):
    def select(self, options, **route):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            script = shutil.copy(Path(__file__).with_name("selector-relocated.sh"), root)
            (root / "emulator").mkdir()
            (root / "emulator/kyty_emulator_mastag_reference").touch(mode=0o700)
            (root / "runtime-implementation.py").write_text('print("")')
            env = dict(PATH=os.environ["PATH"], HOME=tmp, KYTYPS5_DATA_ROOT=tmp,
                       KYTY_EMULATOR_SELECTOR_DRY_RUN="1", KYTYPS5_ZSWAP_SHRINKER="auto",
                       **options, **route)
            result = subprocess.run(["bash", script], env=env, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("Remaining Kyty/LSFG environment overrides:", result.stdout)
            got = {k: v for k, _, v in (line.partition("=") for line in result.stdout.splitlines()) if k in NAMES}
            reported = {k: v for k, _, v in (line.removeprefix("[runtime effective] ").partition("=")
                                             for line in result.stderr.splitlines()
                                             if line.startswith("[runtime effective] ")) if k in NAMES}
            self.assertEqual(got, reported, "every forwarded switch is reported")
            return got

    def test_unset_stays_unset(self):
        self.assertEqual(self.select({}), {})

    def test_explicit_values_forwarded(self):
        on = {INPLACE: "1", PROBE: "1", TEMPORAL: "1", TRANSFER: "srgb"}
        self.assertEqual(self.select(on), on)
        off = {INPLACE: "0", PROBE: "0"}
        self.assertEqual(self.select(off), off)

    def test_malformed_dropped(self):
        for bad in ["2", "yes", "1 ", "", "01", "$(id)", "1\nKYTY_VRR=1"]:
            with self.subTest(bad=bad):
                self.assertEqual(self.select({INPLACE: bad, PROBE: bad, TEMPORAL: bad}), {})
        for bad in ["SRGB", "pq", "linear", "srgb ", "1", "$(id)"]:
            with self.subTest(transfer=bad):
                self.assertEqual(self.select({TRANSFER: bad}), {})

    def test_native_pssr(self):
        for value in ["probe", "linear", "hlx-hdr"]:
            with self.subTest(value=value):
                self.assertEqual(self.select({PSSR: value}), {PSSR: value})
        for bad in ["hlx", "1", "on", "Probe", "linear ", "", "$(id)", "probe\nKYTY_VRR=1"]:
            with self.subTest(bad=bad):
                self.assertEqual(self.select({PSSR: bad}), {})

    def test_safe_launch_and_other_backends_drop_them(self):
        on = {INPLACE: "1", PROBE: "1", TEMPORAL: "1", TRANSFER: "srgb", PSSR: "linear"}
        for route in [dict(KYTYPS5_SAFE_LAUNCH="1"), dict(KYTYPS5_RUNTIME_BACKEND="mastag")]:
            with self.subTest(route=route):
                self.assertEqual(self.select(on, **route), {})


if __name__ == "__main__":
    unittest.main()
