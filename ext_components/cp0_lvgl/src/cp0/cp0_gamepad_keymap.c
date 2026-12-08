/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "cp0_gamepad_keymap.h"

#include "input_keys.h"

#ifndef BTN_SOUTH
#define BTN_SOUTH 0x130
#define BTN_EAST 0x131
#define BTN_SELECT 0x13a
#define BTN_START 0x13b
#define BTN_DPAD_UP 0x220
#define BTN_DPAD_DOWN 0x221
#define BTN_DPAD_LEFT 0x222
#define BTN_DPAD_RIGHT 0x223
#define ABS_X 0x00
#define ABS_Y 0x01
#define ABS_HAT0X 0x10
#define ABS_HAT0Y 0x11
#endif

#ifndef EV_SYN
#define EV_SYN 0x00
#define SYN_REPORT 0
#define SYN_DROPPED 3
#endif

enum cp0_gamepad_event_action cp0_gamepad_event_sync_action(bool *dropped,
                                                             uint32_t type,
                                                             uint32_t code)
{
    if (!dropped)
        return CP0_GAMEPAD_EVENT_IGNORE;
    if (type == EV_SYN && code == SYN_DROPPED) {
        *dropped = true;
        return CP0_GAMEPAD_EVENT_DROPPED;
    }
    if (!*dropped)
        return CP0_GAMEPAD_EVENT_PROCESS;
    if (type == EV_SYN && code == SYN_REPORT) {
        *dropped = false;
        return CP0_GAMEPAD_EVENT_RESYNC;
    }
    return CP0_GAMEPAD_EVENT_IGNORE;
}

uint32_t cp0_gamepad_button_key(uint32_t code)
{
    switch (code) {
    case BTN_SOUTH:
    case BTN_START:
        return KEY_ENTER;
    case BTN_EAST:
    case BTN_SELECT:
        return KEY_ESC;
    case BTN_DPAD_UP:
        return KEY_UP;
    case BTN_DPAD_DOWN:
        return KEY_DOWN;
    case BTN_DPAD_LEFT:
        return KEY_LEFT;
    case BTN_DPAD_RIGHT:
        return KEY_RIGHT;
    default:
        return 0;
    }
}

uint32_t cp0_gamepad_axis_key(uint32_t code,
                              int value,
                              int minimum,
                              int maximum,
                              uint32_t current_key)
{
    if (maximum <= minimum)
        return 0;

    const int64_t range = (int64_t)maximum - minimum;
    const int64_t center = (int64_t)minimum + range / 2;
    const int64_t offset = (int64_t)value - center;

    if (code == ABS_HAT0X || code == ABS_HAT0Y) {
        if (offset == 0)
            return 0;
    }
    else if (code == ABS_X || code == ABS_Y) {
        const int64_t press_threshold = (range + 3) / 4;
        const int64_t release_threshold = (range + 7) / 8;
        if (offset < 0) {
            if (current_key == KEY_LEFT || current_key == KEY_UP) {
                if (-offset < release_threshold)
                    return 0;
            }
            else if (-offset < press_threshold) {
                return 0;
            }
        }
        else if (offset > 0) {
            if (current_key == KEY_RIGHT || current_key == KEY_DOWN) {
                if (offset < release_threshold)
                    return 0;
            }
            else if (offset < press_threshold) {
                return 0;
            }
        }
        else {
            return 0;
        }
    }
    else {
        return 0;
    }

    if (code == ABS_X || code == ABS_HAT0X)
        return offset < 0 ? KEY_LEFT : KEY_RIGHT;
    return offset < 0 ? KEY_UP : KEY_DOWN;
}
