#include "uinput.h"

#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *name;
    unsigned int code;
} KeyName;

static const KeyName key_names[] = {
    {"a", KEY_A}, {"b", KEY_B}, {"c", KEY_C}, {"d", KEY_D},
    {"e", KEY_E}, {"f", KEY_F}, {"g", KEY_G}, {"h", KEY_H},
    {"i", KEY_I}, {"j", KEY_J}, {"k", KEY_K}, {"l", KEY_L},
    {"m", KEY_M}, {"n", KEY_N}, {"o", KEY_O}, {"p", KEY_P},
    {"q", KEY_Q}, {"r", KEY_R}, {"s", KEY_S}, {"t", KEY_T},
    {"u", KEY_U}, {"v", KEY_V}, {"w", KEY_W}, {"x", KEY_X},
    {"y", KEY_Y}, {"z", KEY_Z},
    {"0", KEY_0}, {"1", KEY_1}, {"2", KEY_2}, {"3", KEY_3},
    {"4", KEY_4}, {"5", KEY_5}, {"6", KEY_6}, {"7", KEY_7},
    {"8", KEY_8}, {"9", KEY_9},
    {"esc", KEY_ESC}, {"enter", KEY_ENTER}, {"tab", KEY_TAB},
    {"space", KEY_SPACE}, {"backspace", KEY_BACKSPACE}, {"delete", KEY_DELETE},
    {"left", KEY_LEFT}, {"right", KEY_RIGHT}, {"up", KEY_UP}, {"down", KEY_DOWN},
    {"home", KEY_HOME}, {"end", KEY_END}, {"pageup", KEY_PAGEUP},
    {"pagedown", KEY_PAGEDOWN}, {"shift", KEY_LEFTSHIFT},
    {"ctrl", KEY_LEFTCTRL}, {"alt", KEY_LEFTALT}
};

static void usage(FILE *stream) {
    fprintf(stream,
            "Usage:\n"
            "  dwl-input move X Y [WIDTH HEIGHT]\n"
            "  dwl-input click X Y [left|middle|right]\n"
            "  dwl-input click X Y WIDTH HEIGHT [left|middle|right]\n"
            "  dwl-input key KEY\n"
            "\n"
            "Pointer commands default to a 2560x1440 coordinate range. Supply\n"
            "WIDTH HEIGHT to override it. Coordinates are absolute screenshot pixels.\n"
            "Supported keys include letters, digits, arrows, enter, esc, tab,\n"
            "space, backspace, delete, home, end, pageup, pagedown, shift, ctrl, alt.\n");
}

static int parse_positive(const char *text, int *value) {
    char *end = NULL;
    long parsed = strtol(text, &end, 10);
    if (!text[0] || !end || *end != '\0' || parsed <= 0 || parsed > 100000) {
        return -1;
    }
    *value = (int)parsed;
    return 0;
}

static int parse_coordinate(const char *text, int *value) {
    char *end = NULL;
    long parsed = strtol(text, &end, 10);
    if (!text[0] || !end || *end != '\0' || parsed < 0 || parsed > 100000) {
        return -1;
    }
    *value = (int)parsed;
    return 0;
}

static int find_key(const char *name, unsigned int *code) {
    for (size_t i = 0; i < sizeof(key_names) / sizeof(key_names[0]); ++i) {
        if (strcmp(name, key_names[i].name) == 0) {
            *code = key_names[i].code;
            return 0;
        }
    }
    return -1;
}

static int parse_button(const char *name, DwlMouseButton *button) {
    if (strcmp(name, "left") == 0) {
        *button = DWL_BUTTON_LEFT;
    } else if (strcmp(name, "middle") == 0) {
        *button = DWL_BUTTON_MIDDLE;
    } else if (strcmp(name, "right") == 0) {
        *button = DWL_BUTTON_RIGHT;
    } else {
        return -1;
    }
    return 0;
}

static int fail(const char *message) {
    fprintf(stderr, "dwl-input: %s\n", message);
    return 1;
}

int main(int argc, char **argv) {
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 ||
                      strcmp(argv[1], "-h") == 0)) {
        usage(stdout);
        return 0;
    }
    if (argc < 2) {
        usage(stderr);
        return 2;
    }

    int width = 2560;
    int height = 1440;
    int x = 0;
    int y = 0;
    DwlInput input = {.fd = -1, .width = 0, .height = 0};
    char error[256] = {0};

    if (strcmp(argv[1], "key") == 0) {
        unsigned int keycode = 0;
        if (argc != 3 || find_key(argv[2], &keycode) < 0) {
            usage(stderr);
            return fail("invalid or unsupported key name");
        }
        if (dwl_input_open(&input, 2, 2, error, sizeof(error)) < 0) {
            return fail(error);
        }
        int status = dwl_input_key(&input, (uint16_t)keycode, 1,
                                   error, sizeof(error));
        if (status == 0) {
            status = dwl_input_key(&input, (uint16_t)keycode, 0,
                                   error, sizeof(error));
        }
        dwl_input_close(&input);
        return status == 0 ? 0 : fail(error);
    }

    int is_move = strcmp(argv[1], "move") == 0;
    int is_click = strcmp(argv[1], "click") == 0;
    if ((!is_move && !is_click) || argc < 4 ||
        parse_coordinate(argv[2], &x) < 0 ||
        parse_coordinate(argv[3], &y) < 0) {
        usage(stderr);
        return fail("invalid pointer command or coordinates");
    }

    DwlMouseButton button = DWL_BUTTON_LEFT;
    int dimensions_start = 0;
    if (is_move) {
        if (argc == 6) {
            dimensions_start = 4;
        } else if (argc != 4) {
            usage(stderr);
            return fail("move expects X Y and optional WIDTH HEIGHT");
        }
    } else if (argc == 5) {
        if (parse_button(argv[4], &button) < 0) {
            return fail("button must be left, middle, or right");
        }
    } else if (argc == 6 || argc == 7) {
        dimensions_start = 4;
        if (argc == 7 && parse_button(argv[6], &button) < 0) {
            return fail("button must be left, middle, or right");
        }
    } else if (argc != 4) {
        usage(stderr);
        return fail("click expects X Y, optional button, and optional WIDTH HEIGHT");
    }
    if (dimensions_start &&
        (parse_positive(argv[dimensions_start], &width) < 0 ||
         parse_positive(argv[dimensions_start + 1], &height) < 0)) {
        usage(stderr);
        return fail("WIDTH and HEIGHT must be positive integers");
    }

    if (dwl_input_open(&input, width, height, error, sizeof(error)) < 0) {
        return fail(error);
    }
    int status = dwl_input_move(&input, x, y, error, sizeof(error));
    if (status == 0 && strcmp(argv[1], "click") == 0) {
        status = dwl_input_button(&input, button, 1, error, sizeof(error));
        if (status == 0) {
            status = dwl_input_button(&input, button, 0, error, sizeof(error));
        }
    }
    dwl_input_close(&input);
    return status == 0 ? 0 : fail(error);
}
