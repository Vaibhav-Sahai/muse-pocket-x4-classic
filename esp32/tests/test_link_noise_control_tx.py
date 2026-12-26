# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

"""Exercise production control TX with deterministic DMA pressure and failures."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class LinkNoiseControlTxTest(unittest.TestCase):
    def run_harness(self, case):
        cache = ROOT / ".cache" / "noise-control-tx"
        cache.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=cache) as tmpdir:
            out = Path(tmpdir)
            control = (ROOT / "main/noise_control.cpp").read_text()
            start = control.index("static char s_register_req_id[")
            end = control.index("static TaskHandle_t", start)
            registration_state = control[start:end]
            start = control.index("static void process_inbound_body_chunk(")
            end = control.index("// The session loop's pause", start)
            (out / "control_inbound.inc").write_text(
                registration_state + control[start:end])
            start = control.index("        s_register_acked = false;")
            end = control.index("        char *reg_json", start)
            (out / "control_registration_reset.inc").write_text(control[start:end])
            start = control.index("struct pending_result {")
            end = control.index("};", start) + 2
            (out / "pending_result.inc").write_text(control[start:end] + "\n")
            # Execute the actual receive, silent-link check, queue drain, send,
            # health check and keepalive together. Only socket I/O is doubled.
            start = control.index("        // RX: try to receive a WS frame")
            end = control.index("    s_connected = false;", start)
            end = control.rindex("    }", start, end)
            (out / "control_turn.inc").write_text(control[start:end])
            start = control.index("static constexpr int64_t WS_FRAME_TIMEOUT_US")
            end = control.index("\n", start) + 1
            receive = control[start:end]
            start = control.index("static ssize_t ws_recv_frame_nonblock(")
            end = control.index("// ---- WebSocket upgrade", start)
            receive += control[start:end]
            start = control.index("struct silent_link_check {")
            end = control.index("static session_result_t run_session(", start)
            (out / "control_receive.inc").write_text(receive + control[start:end])
            # The sender, with the DMA headroom checks that gate it.
            start = control.index("static bool flush_outbound(")
            end = control.index("// ---- Agent identity", start)
            constants = "\n".join(line for line in control.splitlines()
                                  if line.startswith(("#define CTRL_STREAM_ID",
                                                      "#define CTRL_BODY_CHUNK_MAX",
                                                      "#define OUT_SVC_SCRATCH",
                                                      "#define OUT_ENV_SCRATCH",
                                                      "#define KEEPALIVE_INTERVAL_MS",
                                                      "#define PONG_TIMEOUT_MS",
                                                      "#define SVC_FRAME_SCRATCH",
                                                      "#define WS_RX_BUF_SIZE",
                                                      "#define IDENTITY_STREAM_ID",
                                                      "#define POCKET_INTRO_STREAM_ID",
                                                      "#define POCKET_STATUS_STREAM_ID",
                                                      "#define POCKET_ANSWER_STREAM_ID")))
            ws_start = control.index("#define WS_BUF_SIZE")
            ws_end = control.index("\n", ws_start)
            constants += "\n" + control[ws_start:ws_end]
            (out / "control_sender.inc").write_text(constants + "\n" + control[start:end])
            start = control.index("cleanup:\n") + len("cleanup:\n")
            end = control.index("    free(ws_buf);", start)
            (out / "control_cleanup.inc").write_text(control[start:end])
            start = control.index("    // Drain any stale results from previous sessions")
            end = control.index("    // 5. Queue link.register", start)
            (out / "control_start_drain.inc").write_text(control[start:end])
            env = {**os.environ, "TMPDIR": tmpdir,
                   "ASAN_OPTIONS": "detect_leaks=0:abort_on_error=1",
                   "UBSAN_OPTIONS": "halt_on_error=1"}
            binary = out / "noise_control_tx"
            json_object = out / "cJSON.o"
            compiled_json = subprocess.run(
                [*shlex.split(os.environ.get("CC", "cc")), "-std=c11",
                 "-Wall", "-Wextra", "-Werror", "-g",
                 "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                 "-c", str(ROOT / "tests/link_fakes/cJSON.c"),
                 "-o", str(json_object)],
                capture_output=True, text=True, env=env,
            )
            self.assertEqual(compiled_json.returncode, 0,
                             compiled_json.stdout + compiled_json.stderr)
            core = ROOT / "components/noise_core"
            core_sources = [core / "src" / (name + ".cpp") for name in (
                "ClientSession", "InitiatorHandshake", "ServiceCodec", "Status",
                "Transport", "TransportFrameCodec")]
            compiled = subprocess.run(
                [*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                 "-Wall", "-Wextra", "-Werror", "-g",
                 "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                 "-I", str(ROOT / "main"), "-I", tmpdir,
                 "-I", str(core / "include"),
                 str(ROOT / "tests/link_noise_control_tx_harness.cpp"),
                 str(json_object),
                 *(str(src) for src in core_sources),
                 "-o", str(binary)],
                capture_output=True, text=True, env=env,
            )
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            ran = subprocess.run([str(binary), case], capture_output=True, text=True, env=env)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_poisoned_session_is_caught_with_nothing_queued(self):
        self.run_harness("poisoned")

    def test_silent_link_reconnects_only_after_the_server_has_answered_a_ping(self):
        for case in ("silent-never-armed", "silent-armed", "silent-other-frames",
                     "silent-answered", "silent-late-loop"):
            with self.subTest(case=case):
                self.run_harness(case)

    def test_control_prefix_stream_and_no_whole_payload_copy(self):
        self.run_harness("stream")

    def test_control_contiguous_pressure_pause_resume_and_keepalives(self):
        for case in ("pressure", "heartbeat"):
            with self.subTest(case=case):
                self.run_harness(case)

    def test_sustained_fragmentation_makes_bounded_progress(self):
        self.run_harness("fragmentation")

    def test_each_control_chunk_requires_total_free_burst_margin(self):
        self.run_harness("burst")

    def test_control_partial_teardown_and_stale_generation(self):
        self.run_harness("lifecycle")

    def test_control_attempted_send_failure_is_fatal(self):
        self.run_harness("failures")

    def test_config_guard_rejects_either_stale_tcp_limit(self):
        source = (ROOT / "cmake" / "validate_config.cmake").read_text()
        start = source.index("if(NOT CONFIG_LWIP_TCP_SND_BUF_DEFAULT")
        guard = source[start:source.index("endif()", start) + len("endif()")]
        cache = ROOT / ".cache" / "noise-control-tx"
        cache.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=cache) as tmpdir:
            script = Path(tmpdir) / "guard.cmake"
            for snd, wnd, accepted in (
                (16384, 16384, True),
                (65535, 16384, False),
                (16384, 65535, False),
            ):
                with self.subTest(snd=snd, wnd=wnd):
                    script.write_text(
                        f"set(CONFIG_LWIP_TCP_SND_BUF_DEFAULT {snd})\n"
                        f"set(CONFIG_LWIP_TCP_WND_DEFAULT {wnd})\n" + guard
                    )
                    ran = subprocess.run(
                        ["cmake", "-P", str(script)],
                        capture_output=True, text=True,
                        env={**os.environ, "TMPDIR": tmpdir},
                    )
                    self.assertEqual(ran.returncode == 0, accepted,
                                     ran.stdout + ran.stderr)
                    if not accepted:
                        self.assertIn("DMA headroom", " ".join(ran.stderr.split()))


if __name__ == "__main__":
    unittest.main()
