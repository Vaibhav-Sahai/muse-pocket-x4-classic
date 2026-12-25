#!/usr/bin/env python3
"""How often the reader looks for a saved network, and that the heartbeat does it."""

from __future__ import annotations

import os
import shlex
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class LinkWifiWatchTest(unittest.TestCase):
    def test_timing(self) -> None:
        cc = shlex.split(os.environ.get("CC", "cc"))
        if not cc or shutil.which(cc[0]) is None:
            raise unittest.SkipTest("C compiler not available")
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / "harness"
            subprocess.run(
                [*cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-g",
                 "-fsanitize=address,undefined", "-I", str(ROOT / "main"),
                 str(ROOT / "tests" / "link_wifi_watch_harness.c"), "-o", str(binary)],
                check=True)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_heartbeat_looks_with_the_gate_and_only_when_paired(self) -> None:
        app = (ROOT / "main" / "app.c").read_text()
        body = app.split("static void look_for_wifi(void) {", 1)[1].split("\n}\n", 1)[0]
        join = body.index("join_saved_networks(")
        for before in ("CONFIG_HOMEHUB_WIFI_SSID[0]", "config_setup_complete()",
                       "config_is_provisioned()", "wifi_watch_due(", "operation_gate_take(0,"):
            self.assertLess(body.index(before), join, before)
        self.assertLess(join, body.index("operation_gate_give()"))
        # Only once the start-up join, which uses the radio without the gate, is over.
        run = app.split("void app_run(void) {", 1)[1]
        self.assertLess(run.index("atomic_store(&s_startup_over, true)"),
                        run.index("look_for_wifi();"))


if __name__ == "__main__":
    unittest.main()
