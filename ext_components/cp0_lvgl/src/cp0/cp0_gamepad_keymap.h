/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum cp0_gamepad_event_action {
    CP0_GAMEPAD_EVENT_PROCESS,
    CP0_GAMEPAD_EVENT_DROPPED,
    CP0_GAMEPAD_EVENT_IGNORE,
    CP0_GAMEPAD_EVENT_RESYNC,
};

enum cp0_gamepad_event_action cp0_gamepad_event_sync_action(bool *dropped,
                                                             uint32_t type,
                                                             uint32_t code);
uint32_t cp0_gamepad_button_key(uint32_t code);
uint32_t cp0_gamepad_axis_key(uint32_t code,
                              int value,
                              int minimum,
                              int maximum,
                              uint32_t current_key);

#ifdef __cplusplus
}
#endif
