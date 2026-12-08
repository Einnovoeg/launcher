/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "../src/cp0/cp0_gamepad_keymap.h"

#include "input_keys.h"

#include <cassert>
#include <cstdint>

int main()
{
    constexpr uint32_t kBtnSouth = 0x130;
    constexpr uint32_t kBtnEast = 0x131;
    constexpr uint32_t kBtnDpadUp = 0x220;
    constexpr uint32_t kBtnDpadDown = 0x221;
    constexpr uint32_t kBtnDpadLeft = 0x222;
    constexpr uint32_t kBtnDpadRight = 0x223;
    constexpr uint32_t kAbsX = 0x00;
    constexpr uint32_t kAbsY = 0x01;
    constexpr uint32_t kAbsHat0X = 0x10;
    constexpr uint32_t kAbsHat0Y = 0x11;

    assert(cp0_gamepad_button_key(kBtnSouth) == KEY_ENTER);
    assert(cp0_gamepad_button_key(kBtnEast) == KEY_ESC);
    assert(cp0_gamepad_button_key(0x13b) == KEY_ENTER);
    assert(cp0_gamepad_button_key(0x13a) == KEY_ESC);
    assert(cp0_gamepad_button_key(kBtnDpadUp) == KEY_UP);
    assert(cp0_gamepad_button_key(kBtnDpadDown) == KEY_DOWN);
    assert(cp0_gamepad_button_key(kBtnDpadLeft) == KEY_LEFT);
    assert(cp0_gamepad_button_key(kBtnDpadRight) == KEY_RIGHT);
    assert(cp0_gamepad_button_key(0xffff) == 0);

    assert(cp0_gamepad_axis_key(kAbsX, -32768, -32768, 32767, 0) == KEY_LEFT);
    assert(cp0_gamepad_axis_key(kAbsX, 32767, -32768, 32767, 0) == KEY_RIGHT);
    assert(cp0_gamepad_axis_key(kAbsY, -32768, -32768, 32767, 0) == KEY_UP);
    assert(cp0_gamepad_axis_key(kAbsY, 32767, -32768, 32767, 0) == KEY_DOWN);
    assert(cp0_gamepad_axis_key(kAbsX, 0, -32768, 32767, 0) == 0);
    assert(cp0_gamepad_axis_key(kAbsX, -20000, -32768, 32767, KEY_LEFT) == KEY_LEFT);
    assert(cp0_gamepad_axis_key(kAbsX, -1000, -32768, 32767, KEY_LEFT) == 0);
    assert(cp0_gamepad_axis_key(kAbsHat0X, -1, -1, 1, 0) == KEY_LEFT);
    assert(cp0_gamepad_axis_key(kAbsHat0X, 1, -1, 1, 0) == KEY_RIGHT);
    assert(cp0_gamepad_axis_key(kAbsHat0Y, -1, -1, 1, 0) == KEY_UP);
    assert(cp0_gamepad_axis_key(kAbsHat0Y, 1, -1, 1, 0) == KEY_DOWN);
    assert(cp0_gamepad_axis_key(kAbsHat0Y, 0, -1, 1, KEY_DOWN) == 0);
    assert(cp0_gamepad_axis_key(0xffff, 1, -1, 1, 0) == 0);
    assert(cp0_gamepad_axis_key(kAbsX, -20000, 32767, -32768, 0) == 0);

    constexpr uint32_t kEvSyn = 0;
    constexpr uint32_t kEvKey = 1;
    constexpr uint32_t kEvAbs = 3;
    constexpr uint32_t kSynReport = 0;
    constexpr uint32_t kSynDropped = 3;
    bool dropped = false;
    assert(cp0_gamepad_event_sync_action(&dropped, kEvKey, kBtnSouth) ==
           CP0_GAMEPAD_EVENT_PROCESS);
    assert(cp0_gamepad_event_sync_action(&dropped, kEvSyn, kSynDropped) ==
           CP0_GAMEPAD_EVENT_DROPPED);
    assert(dropped);
    assert(cp0_gamepad_event_sync_action(&dropped, kEvKey, kBtnSouth) ==
           CP0_GAMEPAD_EVENT_IGNORE);
    assert(cp0_gamepad_event_sync_action(&dropped, kEvAbs, kAbsX) ==
           CP0_GAMEPAD_EVENT_IGNORE);
    assert(cp0_gamepad_event_sync_action(&dropped, kEvSyn, kSynReport) ==
           CP0_GAMEPAD_EVENT_RESYNC);
    assert(!dropped);
    assert(cp0_gamepad_event_sync_action(&dropped, kEvKey, kBtnSouth) ==
           CP0_GAMEPAD_EVENT_PROCESS);
    return 0;
}
