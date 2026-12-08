/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#define _GNU_SOURCE

#include "cp0_gamepad_input.h"

#include "cp0_gamepad_keymap.h"
#include "keyboard_input.h"

#include "input_keys.h"
#include "../../../../SDK/components/utilities/include/sample_log.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <linux/input.h>

#define CP0_GAMEPAD_COUNT 8
#define CP0_GAMEPAD_SCAN_INTERVAL_MS 1000
#define CP0_GAMEPAD_POLL_INTERVAL_MS 20
#define CP0_GAMEPAD_REPEAT_DELAY_MS 400
#define CP0_GAMEPAD_REPEAT_PERIOD_MS 140

enum gamepad_axis {
    GAMEPAD_AXIS_X,
    GAMEPAD_AXIS_Y,
    GAMEPAD_AXIS_HAT_X,
    GAMEPAD_AXIS_HAT_Y,
    GAMEPAD_AXIS_COUNT
};

struct gamepad_device {
    int fd;
    char path[64];
    uint32_t button_key[KEY_MAX + 1];
    struct input_absinfo axis_info[GAMEPAD_AXIS_COUNT];
    bool axis_available[GAMEPAD_AXIS_COUNT];
    uint32_t axis_key[GAMEPAD_AXIS_COUNT];
    bool syn_dropped;
};

static struct gamepad_device gamepads[CP0_GAMEPAD_COUNT];
static uint16_t active_key_refs[KEY_MAX + 1];
static uint64_t key_repeat_at[KEY_MAX + 1];
static pthread_mutex_t lifecycle_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t gamepad_thread;
static bool gamepad_thread_started;
static bool permission_warning_reported;
static atomic_bool shutdown_requested = ATOMIC_VAR_INIT(false);

static uint64_t monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

static void inject_key(uint32_t key, int state)
{
    if (key && cp0_keyboard_inject(key, state, 0) != 0)
        SLOGW("[GAMEPAD] failed to inject key=%u state=%d", key, state);
}

static void activate_key(uint32_t key)
{
    if (!key || key > KEY_MAX)
        return;
    if (active_key_refs[key]++ == 0) {
        key_repeat_at[key] = monotonic_ms() + CP0_GAMEPAD_REPEAT_DELAY_MS;
        inject_key(key, KBD_KEY_PRESSED);
    }
}

static void deactivate_key(uint32_t key)
{
    if (!key || key > KEY_MAX || active_key_refs[key] == 0)
        return;
    if (--active_key_refs[key] == 0) {
        key_repeat_at[key] = 0;
        inject_key(key, KBD_KEY_RELEASED);
    }
}

static void set_button_key(struct gamepad_device *device, uint32_t code, uint32_t key)
{
    if (code > KEY_MAX)
        return;
    const uint32_t previous = device->button_key[code];
    if (previous == key)
        return;
    if (previous)
        deactivate_key(previous);
    device->button_key[code] = key;
    if (key)
        activate_key(key);
}

static void set_axis_key(struct gamepad_device *device, enum gamepad_axis axis, uint32_t key)
{
    const uint32_t previous = device->axis_key[axis];
    if (previous == key)
        return;
    if (previous)
        deactivate_key(previous);
    device->axis_key[axis] = key;
    if (key)
        activate_key(key);
}

static void release_device_inputs(struct gamepad_device *device)
{
    for (uint32_t code = 0; code <= KEY_MAX; ++code)
        set_button_key(device, code, 0);
    for (int axis = 0; axis < GAMEPAD_AXIS_COUNT; ++axis)
        set_axis_key(device, (enum gamepad_axis)axis, 0);
}

static void close_gamepad(struct gamepad_device *device)
{
    if (device->fd >= 0) {
        release_device_inputs(device);
        close(device->fd);
    }
    memset(device, 0, sizeof(*device));
    device->fd = -1;
}

static bool bit_is_set(const unsigned long *bits, unsigned int code)
{
    const unsigned int bits_per_word = (unsigned int)(sizeof(*bits) * 8);
    return (bits[code / bits_per_word] & (1UL << (code % bits_per_word))) != 0;
}

static bool has_gamepad_buttons(int fd)
{
    unsigned long event_bits[(EV_MAX / (sizeof(unsigned long) * 8)) + 1] = {0};
    unsigned long key_bits[(KEY_MAX / (sizeof(unsigned long) * 8)) + 1] = {0};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(event_bits)), event_bits) < 0 ||
        !bit_is_set(event_bits, EV_KEY) ||
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0)
        return false;

    return bit_is_set(key_bits, BTN_GAMEPAD) || bit_is_set(key_bits, BTN_JOYSTICK) ||
           bit_is_set(key_bits, BTN_SOUTH) || bit_is_set(key_bits, BTN_EAST) ||
           bit_is_set(key_bits, BTN_START) || bit_is_set(key_bits, BTN_SELECT) ||
           bit_is_set(key_bits, BTN_DPAD_UP) || bit_is_set(key_bits, BTN_DPAD_DOWN) ||
           bit_is_set(key_bits, BTN_DPAD_LEFT) || bit_is_set(key_bits, BTN_DPAD_RIGHT);
}

static int axis_index(uint32_t code)
{
    switch (code) {
    case ABS_X:
        return GAMEPAD_AXIS_X;
    case ABS_Y:
        return GAMEPAD_AXIS_Y;
    case ABS_HAT0X:
        return GAMEPAD_AXIS_HAT_X;
    case ABS_HAT0Y:
        return GAMEPAD_AXIS_HAT_Y;
    default:
        return -1;
    }
}

static void update_axis(struct gamepad_device *device, uint32_t code, int value)
{
    const int axis = axis_index(code);
    if (axis < 0 || !device->axis_available[axis])
        return;
    const uint32_t next_key = cp0_gamepad_axis_key(code,
                                                   value,
                                                   device->axis_info[axis].minimum,
                                                   device->axis_info[axis].maximum,
                                                   device->axis_key[axis]);
    set_axis_key(device, (enum gamepad_axis)axis, next_key);
}

static void resynchronize_gamepad(struct gamepad_device *device)
{
    unsigned long key_bits[(KEY_MAX / (sizeof(unsigned long) * 8)) + 1] = {0};
    const bool have_key_state = ioctl(device->fd, EVIOCGKEY(sizeof(key_bits)), key_bits) >= 0;
    if (!have_key_state)
        SLOGW("[GAMEPAD] failed to read button state while resynchronizing %s: %s",
              device->path, strerror(errno));

    for (uint32_t code = 0; code <= KEY_MAX; ++code) {
        const uint32_t key = cp0_gamepad_button_key(code);
        if (key)
            set_button_key(device, code,
                           have_key_state && bit_is_set(key_bits, code) ? key : 0);
    }

    const uint32_t codes[GAMEPAD_AXIS_COUNT] = {ABS_X, ABS_Y, ABS_HAT0X, ABS_HAT0Y};
    for (int axis = 0; axis < GAMEPAD_AXIS_COUNT; ++axis) {
        struct input_absinfo info;
        if (ioctl(device->fd, EVIOCGABS(codes[axis]), &info) == 0) {
            device->axis_info[axis] = info;
            device->axis_available[axis] = true;
            update_axis(device, codes[axis], info.value);
        }
        else if (device->axis_available[axis]) {
            SLOGW("[GAMEPAD] failed to read axis %u while resynchronizing %s: %s",
                  codes[axis], device->path, strerror(errno));
            set_axis_key(device, (enum gamepad_axis)axis, 0);
        }
    }
}

static void process_event(struct gamepad_device *device, const struct input_event *event)
{
    const enum cp0_gamepad_event_action action =
        cp0_gamepad_event_sync_action(&device->syn_dropped, event->type, event->code);
    if (action == CP0_GAMEPAD_EVENT_DROPPED) {
        release_device_inputs(device);
        return;
    }
    if (action == CP0_GAMEPAD_EVENT_IGNORE)
        return;
    if (action == CP0_GAMEPAD_EVENT_RESYNC) {
        resynchronize_gamepad(device);
        return;
    }

    if (event->type == EV_KEY) {
        const uint32_t key = cp0_gamepad_button_key(event->code);
        if (!key || event->code > KEY_MAX)
            return;
        if (event->value == 1)
            set_button_key(device, event->code, key);
        else if (event->value == 0)
            set_button_key(device, event->code, 0);
    }
    else if (event->type == EV_ABS) {
        update_axis(device, event->code, event->value);
    }
}

static bool device_is_open(const char *path)
{
    for (int i = 0; i < CP0_GAMEPAD_COUNT; ++i)
        if (gamepads[i].fd >= 0 && strcmp(gamepads[i].path, path) == 0)
            return true;
    return false;
}

static void configure_axes(struct gamepad_device *device)
{
    const uint32_t codes[GAMEPAD_AXIS_COUNT] = {ABS_X, ABS_Y, ABS_HAT0X, ABS_HAT0Y};
    for (int axis = 0; axis < GAMEPAD_AXIS_COUNT; ++axis) {
        if (ioctl(device->fd, EVIOCGABS(codes[axis]), &device->axis_info[axis]) == 0) {
            device->axis_available[axis] = true;
            update_axis(device, codes[axis], device->axis_info[axis].value);
        }
    }
}

static void scan_gamepads(void)
{
    DIR *directory = opendir("/dev/input");
    if (!directory) {
        SLOGW("[GAMEPAD] unable to scan /dev/input: %s", strerror(errno));
        return;
    }

    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        if (strncmp(entry->d_name, "event", 5) != 0 || !entry->d_name[5])
            continue;

        char path[64];
        const int length = snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
        if (length <= 0 || (size_t)length >= sizeof(path) || device_is_open(path))
            continue;

        int slot = -1;
        for (int i = 0; i < CP0_GAMEPAD_COUNT; ++i)
            if (gamepads[i].fd < 0) {
                slot = i;
                break;
            }
        if (slot < 0)
            break;

        const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            if (errno == EACCES && !permission_warning_reported) {
                SLOGW("[GAMEPAD] cannot read %s; check /dev/input permissions", path);
                permission_warning_reported = true;
            }
            continue;
        }
        if (!has_gamepad_buttons(fd)) {
            close(fd);
            continue;
        }

        struct gamepad_device *device = &gamepads[slot];
        device->fd = fd;
        snprintf(device->path, sizeof(device->path), "%s", path);
        configure_axes(device);
        SLOGI("[GAMEPAD] using controller input %s", path);
    }
    closedir(directory);
}

static void repeat_held_directions(void)
{
    const uint64_t now = monotonic_ms();
    const uint32_t keys[] = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        const uint32_t key = keys[i];
        if (active_key_refs[key] == 0 || key_repeat_at[key] == 0 || now < key_repeat_at[key])
            continue;
        inject_key(key, KBD_KEY_REPEATED);
        key_repeat_at[key] = now + CP0_GAMEPAD_REPEAT_PERIOD_MS;
    }
}

static void *gamepad_read_thread(void *unused)
{
    (void)unused;
    for (int i = 0; i < CP0_GAMEPAD_COUNT; ++i)
        gamepads[i].fd = -1;

    scan_gamepads();
    uint64_t next_scan = monotonic_ms() + CP0_GAMEPAD_SCAN_INTERVAL_MS;
    while (!atomic_load_explicit(&shutdown_requested, memory_order_acquire)) {
        struct pollfd poll_fds[CP0_GAMEPAD_COUNT];
        int slots[CP0_GAMEPAD_COUNT];
        nfds_t count = 0;
        for (int i = 0; i < CP0_GAMEPAD_COUNT; ++i) {
            if (gamepads[i].fd < 0)
                continue;
            poll_fds[count] = (struct pollfd){.fd = gamepads[i].fd, .events = POLLIN};
            slots[count] = i;
            ++count;
        }

        const int result = poll(poll_fds, count, CP0_GAMEPAD_POLL_INTERVAL_MS);
        if (result < 0 && errno != EINTR) {
            SLOGW("[GAMEPAD] poll failed: %s", strerror(errno));
            for (int i = 0; i < CP0_GAMEPAD_COUNT; ++i)
                close_gamepad(&gamepads[i]);
        }
        if (result > 0) {
            for (nfds_t i = 0; i < count; ++i) {
                struct gamepad_device *device = &gamepads[slots[i]];
                if (poll_fds[i].revents & POLLIN) {
                    struct input_event event;
                    ssize_t bytes;
                    while ((bytes = read(device->fd, &event, sizeof(event))) == sizeof(event))
                        process_event(device, &event);
                    if (bytes < 0 && errno != EAGAIN && errno != EINTR)
                        poll_fds[i].revents |= POLLHUP;
                    else if (bytes == 0)
                        poll_fds[i].revents |= POLLHUP;
                }
                if (poll_fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                    SLOGI("[GAMEPAD] controller disconnected: %s", device->path);
                    close_gamepad(device);
                }
            }
        }

        repeat_held_directions();
        const uint64_t now = monotonic_ms();
        if (now >= next_scan) {
            scan_gamepads();
            next_scan = now + CP0_GAMEPAD_SCAN_INTERVAL_MS;
        }
    }

    for (int i = 0; i < CP0_GAMEPAD_COUNT; ++i)
        close_gamepad(&gamepads[i]);
    return NULL;
}

void cp0_gamepad_input_start(void)
{
    pthread_mutex_lock(&lifecycle_mutex);
    if (gamepad_thread_started) {
        pthread_mutex_unlock(&lifecycle_mutex);
        return;
    }

    atomic_store_explicit(&shutdown_requested, false, memory_order_release);
    const int result = pthread_create(&gamepad_thread, NULL, gamepad_read_thread, NULL);
    if (result != 0) {
        SLOGE("[GAMEPAD] unable to start controller input thread: %s", strerror(result));
        pthread_mutex_unlock(&lifecycle_mutex);
        return;
    }
    gamepad_thread_started = true;
    pthread_mutex_unlock(&lifecycle_mutex);
}

void cp0_gamepad_input_stop(void)
{
    pthread_mutex_lock(&lifecycle_mutex);
    if (!gamepad_thread_started) {
        pthread_mutex_unlock(&lifecycle_mutex);
        return;
    }
    atomic_store_explicit(&shutdown_requested, true, memory_order_release);
    const pthread_t thread = gamepad_thread;
    pthread_mutex_unlock(&lifecycle_mutex);

    const int result = pthread_join(thread, NULL);
    if (result != 0) {
        SLOGE("[GAMEPAD] unable to stop controller input thread: %s", strerror(result));
        return;
    }

    pthread_mutex_lock(&lifecycle_mutex);
    gamepad_thread_started = false;
    pthread_mutex_unlock(&lifecycle_mutex);
}
