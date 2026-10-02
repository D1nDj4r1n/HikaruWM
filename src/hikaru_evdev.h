/* Button and key codes. Linux keeps them in linux/input-event-codes.h.
 * FreeBSD keeps the same numbers in dev/evdev/input-event-codes.h, installed
 * with the evdev headers. The values (BTN_LEFT and the rest) match, so the
 * input adapter does not care which header supplied them.
 */
#ifndef HIKARU_EVDEV_H
#define HIKARU_EVDEV_H

#if defined(__FreeBSD__)
#include <dev/evdev/input-event-codes.h>
#else
#include <linux/input-event-codes.h>
#endif

#endif
