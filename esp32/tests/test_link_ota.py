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

from __future__ import annotations

import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


def function_source(source: str, signature: str) -> str:
    start = source.index(signature)
    brace = source.index("{", start)
    depth = 0
    for end in range(brace, len(source)):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
            if depth == 0:
                return source[start : end + 1]
    raise AssertionError(f"Unclosed function: {signature}")


class LinkOtaTest(unittest.TestCase):
    def compile_and_run(self, sources: list[Path], include: Path) -> str:
        compiler = shlex.split(os.environ.get("CC", "cc"))
        if not compiler or shutil.which(compiler[0]) is None:
            self.skipTest("C compiler unavailable")
        binary = include / "ota-test"
        compiled = subprocess.run(
            [*compiler, "-std=c11", "-D_GNU_SOURCE", "-Wall", "-Wextra", "-Werror",
             "-DLINK_FAKE_CUSTOM_TASKS=1",
             "-I", str(include), "-I", str(ROOT / "tests/link_fakes"),
             "-I", str(ROOT / "main"), *map(str, sources), "-o", str(binary)],
            capture_output=True, text=True,
        )
        self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
        ran = subprocess.run([str(binary)], capture_output=True, text=True)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        return ran.stdout

    def test_requests_from_muse_are_refused(self) -> None:
        noise = (ROOT / "main/noise_control.cpp").read_text()
        functions = "\n".join(function_source(noise, signature) for signature in (
            "static void refuse_remote_update(",
            "static void handle_invoke_request(",
        ))
        with tempfile.TemporaryDirectory() as name:
            tmp = Path(name)
            source = tmp / "invoke.c"
            # Only what handle_invoke_request needs is here: anything that
            # started a download or a task would fail to compile.
            source.write_text('''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_app_desc.h"
#define nullptr NULL
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
typedef uint64_t noise_ctrl_session_generation_t;
static esp_app_desc_t app = { .version = "999.0.0" };
const esp_app_desc_t *esp_app_get_description(void) { return &app; }
static int results;
static void notify_status(const char *status) { (void)status; assert(!"Unexpected status"); }
static void send_device_health(noise_ctrl_session_generation_t generation, const char *id) {
    (void)generation; (void)id;
    assert(!"Unexpected health request");
}
static cJSON *(*s_command_cb)(const char *, cJSON *, const char *, noise_ctrl_session_generation_t);
static cJSON *other_command(const char *command, cJSON *params, const char *id,
                            noise_ctrl_session_generation_t generation) {
    (void)command; (void)params; (void)id; (void)generation;
    assert(!"An update request must not reach the app's commands");
    return NULL;
}
static void queue_result(noise_ctrl_session_generation_t generation, const char *id, cJSON *result) {
    assert(generation == 42 && strcmp(id, "request") == 0);
    assert(cJSON_IsTrue(cJSON_GetObjectItem(result, "ok")));
    puts(cJSON_GetObjectItem(result, "payload_json")->valuestring);
    cJSON_Delete(result);
    results++;
}
''' + functions + '''
int main(void) {
    const char *params[] = {
        "{\\"url\\":\\"https://example.com/fw.bin\\"}",
        "{\\"url\\":\\"https://example.com/fw.bin\\",\\"force\\":true}",
        "{}",
    };
    s_command_cb = other_command;
    for (int i = 0; i < 3; i++) {
        char request[256];
        snprintf(request, sizeof(request),
                 "{\\"method\\":\\"link.invoke\\",\\"id\\":\\"request\\","
                 "\\"command\\":\\"device.ota\\",\\"params\\":%s}", params[i]);
        handle_invoke_request(request, strlen(request), 42);
        assert(results == i + 1);
    }
    return 0;
}
''')
            output = self.compile_and_run([source, ROOT / "tests/link_fakes/cJSON.c"], tmp)
            replies = [json.loads(line) for line in output.splitlines()]
            self.assertEqual(
                replies, [{"status": "skipped", "version": "", "running": "999.0.0"}] * 3,
            )

    def test_requests_from_the_phone_are_refused(self) -> None:
        ble = (ROOT / "main/ble_server.c").read_text()
        dispatch = function_source(ble, "static void dispatch_command_ex(")
        branch = function_source(dispatch, 'decrypted && strcmp(act, "device.ota") == 0')
        self.assertEqual(branch.count(";"), 1)
        self.assertIn('ble_server_send_status("ota_skipped");', branch)
        # An update address sent with the Wi-Fi details is not read at all.
        self.assertNotIn("ota_url", ble)

    def test_nothing_can_download_firmware(self) -> None:
        for path in (ROOT / "main").rglob("*"):
            if path.suffix in (".c", ".cpp", ".h"):
                source = path.read_text()
                for call in ("esp_https_ota", "esp_ota_begin", "esp_ota_write"):
                    self.assertNotIn(call, source, path)

    def test_registration_does_not_offer_updates(self) -> None:
        noise = (ROOT / "main/noise_control.cpp").read_text()
        functions = "\n".join(function_source(noise, signature) for signature in (
            "static cJSON *string_param(",
            "static void add_command(",
            "static void add_register_metadata_string(",
            "static char *build_register_json(",
        ))
        with tempfile.TemporaryDirectory() as name:
            tmp = Path(name)
            source = tmp / "registration.c"
            # These builders use the C subset of C++, with nullptr as the only
            # exception. Execute them with the same cJSON fake as other tests.
            source.write_text('''
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_app_desc.h"
#define nullptr NULL
static esp_app_desc_t app = { .version = "999.0.0" };
const esp_app_desc_t *esp_app_get_description(void) { return &app; }
static char s_wifi_ssid[33] = "test-wifi", s_register_req_id[40];
static const char *s_node_id = "test-node", *s_display_name = "Test device";
static void copy_wifi_ssid(char *out, size_t size) { snprintf(out, size, "%s", s_wifi_ssid); }
static void make_uuid(char *out, size_t size) { snprintf(out, size, "test-request"); }
static bool led_status_display_info(int *width, int *height) { *width = 480; *height = 480; return true; }
static int led_status_display_bits(void) { return 1; }
''' + functions + '''
int main(void) {
    char *json = build_register_json();
    assert(json);
    puts(json);
    free(json);
    return 0;
}
''')
            output = self.compile_and_run([source, ROOT / "tests/link_fakes/cJSON.c"], tmp)
            params = json.loads(output)["params"]
            commands = params["commands_v2"]
            self.assertIn("device.health", commands)
            self.assertNotIn("device.discover", commands)
            self.assertNotIn("device.ota", commands)
            self.assertEqual(params["version"], "999.0.0")


if __name__ == "__main__":
    unittest.main()
