/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cJSON cJSON;

typedef uint64_t noise_ctrl_session_generation_t;

static inline noise_ctrl_session_generation_t
noise_ctrl_next_session_generation(noise_ctrl_session_generation_t current) {
    current++;
    return current == 0 ? 1 : current;
}

static inline bool noise_ctrl_session_is_current(
    noise_ctrl_session_generation_t result_generation,
    noise_ctrl_session_generation_t current_generation) {
    return result_generation != 0 && result_generation == current_generation;
}

// 24 hours, in microseconds.
static const uint64_t NOISE_CTRL_HEARTBEAT_INTERVAL_US = 86400000000ULL;

// Traffic does not affect the heartbeat deadline; a new session starts unsent.
static inline bool noise_ctrl_heartbeat_due(
    bool registered, bool sent, uint64_t now_us, uint64_t last_sent_us) {
    return registered &&
           (!sent || now_us - last_sent_us >= NOISE_CTRL_HEARTBEAT_INTERVAL_US);
}

typedef void (*noise_ctrl_status_cb)(const char *status);

typedef cJSON *(*noise_ctrl_command_cb)(const char *command, cJSON *params,
                                       const char *request_id,
                                       noise_ctrl_session_generation_t session_generation);

void noise_ctrl_init(const char *node_id, const char *display_name,
                     noise_ctrl_status_cb on_status);

void noise_ctrl_set_command_cb(noise_ctrl_command_cb cb);

// Called from the session task with the agent's name (GET /identity) once per
// Noise session, shortly after the device registers.
typedef void (*noise_ctrl_agent_name_cb)(const char *name);

void noise_ctrl_set_agent_name_cb(noise_ctrl_agent_name_cb cb);

// Override the Noise host. NULL or empty restores the compiled default.
void noise_ctrl_set_host(const char *host);

bool noise_ctrl_connect(const char *vm_id, const char *auth_token,
                        const char *network_ssid);

void noise_ctrl_disconnect(void);

bool noise_ctrl_is_connected(void);

void noise_ctrl_send_command_result(
    noise_ctrl_session_generation_t session_generation,
    const char *request_id, cJSON *result);

#ifdef __cplusplus
}
#endif
