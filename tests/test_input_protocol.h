#ifndef HIKARU_TEST_INPUT_PROTOCOL_H
#define HIKARU_TEST_INPUT_PROTOCOL_H

#include <stdint.h>

enum test_input_command {
    TEST_INPUT_SNAPSHOT,
    TEST_INPUT_KEY,
    TEST_INPUT_MOTION,
    TEST_INPUT_BUTTON,
    TEST_INPUT_AXIS,
    TEST_INPUT_REMOVE_KEYBOARD,
    TEST_INPUT_ADD_HELD_KEYBOARD,
    TEST_INPUT_REMOVE_POINTER,
    TEST_INPUT_SWIPE,
    TEST_INPUT_PINCH,
    TEST_INPUT_HOLD,
    TEST_INPUT_OUTPUT_CONFIGURATION,
    /* The seat goes to another console; with state set, the backend notices
     * at once that the devices went, else only when the seat is back. */
    TEST_INPUT_SEAT_AWAY,
    /* It returns, and the first key, code, is pressed and released. */
    TEST_INPUT_SEAT_BACK
};

struct test_input_request {
    enum test_input_command command;
    int device;
    uint32_t code;
    uint32_t state;
    double x;
    double y;
};

struct test_input_reply {
    int clients;
    int surfaces;
    int views;
    int focus_view_id;
    int pointer_surface_id;
    int selection_client_id;
    int keyboards;
    int pointers;
    int pressed_keys;
    int shortcut_inhibit;
    int pointer_x;
    int pointer_y;
    int pointer_locked;
    int pointer_confined;
    int ime;
    int ime_grab;
    int primary_selection_client_id;
    /* Virtual terminals asked for so far, and the last one. */
    int vt_requests;
    int last_vt;
};

#endif
