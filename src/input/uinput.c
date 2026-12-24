#include "uinput.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static void set_error(char *errbuf, unsigned long errlen, const char *message) {
    if (errbuf && errlen > 0) {
        snprintf(errbuf, errlen, "%s", message);
    }
}

static void set_errno_error(char *errbuf, unsigned long errlen,
                            const char *operation) {
    if (errbuf && errlen > 0) {
        snprintf(errbuf, errlen, "%s: %s", operation, strerror(errno));
    }
}

static int ioctl_bit(int fd, unsigned long request, unsigned int bit,
                     char *errbuf, unsigned long errlen) {
    if (ioctl(fd, request, bit) < 0) {
        set_errno_error(errbuf, errlen, "uinput capability setup failed");
        return -1;
    }
    return 0;
}

static int write_event(int fd, unsigned short type, unsigned short code,
                       int value, char *errbuf, unsigned long errlen) {
    struct input_event event = {0};
    event.type = type;
    event.code = code;
    event.value = value;

    const unsigned char *cursor = (const unsigned char *)&event;
    size_t remaining = sizeof(event);
    while (remaining > 0) {
        ssize_t written = write(fd, cursor, remaining);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            set_errno_error(errbuf, errlen, "could not write uinput event");
            return -1;
        }
        cursor += (size_t)written;
        remaining -= (size_t)written;
    }
    return 0;
}

static int sync_events(int fd, char *errbuf, unsigned long errlen) {
    return write_event(fd, EV_SYN, SYN_REPORT, 0, errbuf, errlen);
}

static int supported_key(unsigned int code) {
    return (code >= KEY_1 && code <= KEY_0) ||
           (code >= KEY_Q && code <= KEY_P) ||
           (code >= KEY_A && code <= KEY_L) ||
           (code >= KEY_Z && code <= KEY_M) ||
           code == KEY_ESC || code == KEY_ENTER || code == KEY_TAB ||
           code == KEY_SPACE || code == KEY_BACKSPACE || code == KEY_DELETE ||
           code == KEY_LEFT || code == KEY_RIGHT || code == KEY_UP ||
           code == KEY_DOWN || code == KEY_HOME || code == KEY_END ||
           code == KEY_PAGEUP || code == KEY_PAGEDOWN ||
           code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT ||
           code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL ||
           code == KEY_LEFTALT || code == KEY_RIGHTALT;
}

int dwl_input_open(DwlInput *input, int width, int height,
                   char *errbuf, unsigned long errlen) {
    if (!input || width <= 0 || height <= 0) {
        set_error(errbuf, errlen, "valid input state and screen dimensions are required");
        return -1;
    }

    input->fd = -1;
    input->width = width;
    input->height = height;

    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        set_errno_error(errbuf, errlen, "could not open /dev/uinput");
        return -1;
    }

    const unsigned int key_codes[] = {
        BTN_LEFT, BTN_MIDDLE, BTN_RIGHT,
        KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0,
        KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I, KEY_O, KEY_P,
        KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H, KEY_J, KEY_K, KEY_L,
        KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B, KEY_N, KEY_M,
        KEY_ESC, KEY_ENTER, KEY_TAB, KEY_SPACE, KEY_BACKSPACE, KEY_DELETE,
        KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_HOME, KEY_END,
        KEY_PAGEUP, KEY_PAGEDOWN, KEY_LEFTSHIFT, KEY_RIGHTSHIFT,
        KEY_LEFTCTRL, KEY_RIGHTCTRL, KEY_LEFTALT, KEY_RIGHTALT
    };

    if (ioctl_bit(fd, UI_SET_EVBIT, EV_KEY, errbuf, errlen) < 0 ||
        ioctl_bit(fd, UI_SET_EVBIT, EV_ABS, errbuf, errlen) < 0 ||
        ioctl_bit(fd, UI_SET_ABSBIT, ABS_X, errbuf, errlen) < 0 ||
        ioctl_bit(fd, UI_SET_ABSBIT, ABS_Y, errbuf, errlen) < 0 ||
        ioctl_bit(fd, UI_SET_PROPBIT, INPUT_PROP_POINTER, errbuf, errlen) < 0) {
        close(fd);
        return -1;
    }

    for (size_t i = 0; i < sizeof(key_codes) / sizeof(key_codes[0]); ++i) {
        if (ioctl_bit(fd, UI_SET_KEYBIT, key_codes[i], errbuf, errlen) < 0) {
            close(fd);
            return -1;
        }
    }

    struct uinput_user_dev device = {0};
    snprintf(device.name, UINPUT_MAX_NAME_SIZE, "dwl-ctl virtual keyboard and pointer");
    device.id.bustype = BUS_USB;
    device.id.vendor = 0x1d6b;
    device.id.product = 0x0104;
    device.id.version = 1;
    device.absmin[ABS_X] = 0;
    device.absmax[ABS_X] = width - 1;
    device.absmin[ABS_Y] = 0;
    device.absmax[ABS_Y] = height - 1;

    const unsigned char *cursor = (const unsigned char *)&device;
    size_t remaining = sizeof(device);
    while (remaining > 0) {
        ssize_t written = write(fd, cursor, remaining);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            set_errno_error(errbuf, errlen, "could not configure uinput device");
            close(fd);
            return -1;
        }
        cursor += (size_t)written;
        remaining -= (size_t)written;
    }

    if (ioctl(fd, UI_DEV_CREATE) < 0) {
        set_errno_error(errbuf, errlen, "could not create uinput device");
        close(fd);
        return -1;
    }

    input->fd = fd;
    return 0;
}

void dwl_input_close(DwlInput *input) {
    if (!input || input->fd < 0) {
        return;
    }
    ioctl(input->fd, UI_DEV_DESTROY);
    close(input->fd);
    input->fd = -1;
}

int dwl_input_move(DwlInput *input, int x, int y,
                   char *errbuf, unsigned long errlen) {
    if (!input || input->fd < 0 || x < 0 || y < 0 ||
        x >= input->width || y >= input->height) {
        set_error(errbuf, errlen, "pointer coordinates are outside the configured screen bounds");
        return -1;
    }
    if (write_event(input->fd, EV_ABS, ABS_X, x, errbuf, errlen) < 0 ||
        write_event(input->fd, EV_ABS, ABS_Y, y, errbuf, errlen) < 0) {
        return -1;
    }
    return sync_events(input->fd, errbuf, errlen);
}

int dwl_input_button(DwlInput *input, DwlMouseButton button, int pressed,
                     char *errbuf, unsigned long errlen) {
    unsigned int code;
    switch (button) {
    case DWL_BUTTON_LEFT: code = BTN_LEFT; break;
    case DWL_BUTTON_MIDDLE: code = BTN_MIDDLE; break;
    case DWL_BUTTON_RIGHT: code = BTN_RIGHT; break;
    default:
        set_error(errbuf, errlen, "unsupported mouse button");
        return -1;
    }
    if (!input || input->fd < 0) {
        set_error(errbuf, errlen, "input device is not open");
        return -1;
    }
    if (write_event(input->fd, EV_KEY, code, pressed ? 1 : 0, errbuf, errlen) < 0) {
        return -1;
    }
    return sync_events(input->fd, errbuf, errlen);
}

int dwl_input_key(DwlInput *input, uint16_t keycode, int pressed,
                  char *errbuf, unsigned long errlen) {
    if (!input || input->fd < 0 || !supported_key(keycode)) {
        set_error(errbuf, errlen, "unsupported keycode or closed input device");
        return -1;
    }
    if (write_event(input->fd, EV_KEY, keycode, pressed ? 1 : 0, errbuf, errlen) < 0) {
        return -1;
    }
    return sync_events(input->fd, errbuf, errlen);
}
