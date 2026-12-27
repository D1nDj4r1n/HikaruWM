/* A keyboard for the seat test: one evdev device that plays what stdin says.
 *
 *   +125    press the key with evdev code 125
 *   -125    release it
 *   =word1  type lowercase letters and digits
 *   ~200    wait 200 ms
 *
 * One of these per line. It says "ready" once the device exists, and the
 * device goes away with the process. Needs write access to /dev/uinput. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#ifdef __FreeBSD__
#include <dev/evdev/input.h>
#include <dev/evdev/uinput.h>
#else
#include <linux/input.h>
#include <linux/uinput.h>
#endif

static void fail(const char *what) {
    fprintf(stderr, "uinput-keyboard: %s: %s\n", what, strerror(errno));
    exit(1);
}

static void wait_ms(long ms) {
    const struct timespec time = { .tv_sec = ms / 1000, .tv_nsec = ms % 1000 * 1000000L };
    nanosleep(&time, NULL);
}

static void emit(int device, unsigned short type, unsigned short code, int value) {
    struct input_event event;
    memset(&event, 0, sizeof(event));
    event.type = type;
    event.code = code;
    event.value = value;
    if (write(device, &event, sizeof(event)) != (ssize_t)sizeof(event)) {
        fail("writing an event");
    }
}

static void key(int device, int code, int pressed) {
    if (code <= 0 || code > KEY_MAX) {
        fprintf(stderr, "uinput-keyboard: no key %d\n", code);
        exit(1);
    }
    emit(device, EV_KEY, (unsigned short)code, pressed);
    emit(device, EV_SYN, SYN_REPORT, 0);
    wait_ms(15);
}

static int code_of(char character) {
    static const int letters[26] = {
        KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J, KEY_K, KEY_L, KEY_M,
        KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z
    };
    if (character >= 'a' && character <= 'z') {
        return letters[character - 'a'];
    }
    if (character >= '1' && character <= '9') {
        return KEY_1 + (character - '1');
    }
    return character == '0' ? KEY_0 : -1;
}

int main(void) {
    const int device = open("/dev/uinput", O_WRONLY);
    if (device < 0) {
        fail("/dev/uinput");
    }
    if (ioctl(device, UI_SET_EVBIT, EV_KEY) < 0 || ioctl(device, UI_SET_EVBIT, EV_SYN) < 0) {
        fail("event types");
    }
    /* A full keyboard, as libinput and udev expect of one. */
    for (int code = KEY_ESC; code < KEY_MICMUTE; ++code) {
        if (ioctl(device, UI_SET_KEYBIT, code) < 0) {
            fail("keys");
        }
    }
    struct uinput_user_dev setup;
    memset(&setup, 0, sizeof(setup));
    snprintf(setup.name, sizeof(setup.name), "Hikaru test keyboard");
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x1209;
    setup.id.product = 0x0001;
    setup.id.version = 1;
    if (write(device, &setup, sizeof(setup)) != (ssize_t)sizeof(setup) || ioctl(device, UI_DEV_CREATE) < 0) {
        fail("creating the device");
    }
    puts("ready");
    fflush(stdout);

    char line[128];
    while (fgets(line, sizeof(line), stdin) != NULL) {
        line[strcspn(line, "\n")] = '\0';
        const int number = atoi(line + (line[0] != '\0'));
        switch (line[0]) {
        case '\0': break;
        case '+': key(device, number, 1); break;
        case '-': key(device, number, 0); break;
        case '~': wait_ms(number); break;
        case '=':
            for (const char *character = line + 1; *character != '\0'; ++character) {
                const int code = code_of(*character);
                key(device, code, 1);
                key(device, code, 0);
            }
            break;
        default:
            fprintf(stderr, "uinput-keyboard: unknown line: %s\n", line);
            return 1;
        }
    }
    ioctl(device, UI_DEV_DESTROY);
    close(device);
    return 0;
}
