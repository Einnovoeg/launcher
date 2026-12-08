/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint32_t cp0_gamepad_button_key(uint32_t code);
uint32_t cp0_gamepad_axis_key(uint32_t code,
                              int value,
                              int minimum,
                              int maximum,
                              uint32_t current_key);

#ifdef __cplusplus
}
#endif
