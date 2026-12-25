#!/usr/bin/env python3
"""The Wi-Fi setup page: the form, the names in it and the name lookups."""

from __future__ import annotations

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class LinkWifiSetupPageTest(unittest.TestCase):
    def test_page(self) -> None:
        cc = shlex.split(os.environ.get("CC", "cc"))
        if not cc or shutil.which(cc[0]) is None:
            raise unittest.SkipTest("C compiler not available")
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / "harness"
            subprocess.run(
                [*cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-g",
                 "-fsanitize=address,undefined", "-I", str(ROOT / "main"),
                 str(ROOT / "tests" / "link_wifi_setup_page_harness.c"),
                 str(ROOT / "main" / "wifi_setup_page.c"), "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
