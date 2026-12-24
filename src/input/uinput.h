#ifndef DWL_CTL_UINPUT_H
#define DWL_CTL_UINPUT_H

#include <stdint.h>

typedef struct {
    int fd;
    int width;
    int height;
} DwlInput;

typedef enum {
    DWL_BUTTON_LEFT,
    DWL_BUTTON_MIDDLE,
    DWL_BUTTON_RIGHT
} DwlMouseButton;

int dwl_input_open(DwlInput *input, int width, int height,
                   char *errbuf, unsigned long errlen);
void dwl_input_close(DwlInput *input);
int dwl_input_move(DwlInput *input, int x, int y,
                   char *errbuf, unsigned long errlen);
int dwl_input_button(DwlInput *input, DwlMouseButton button, int pressed,
                     char *errbuf, unsigned long errlen);
int dwl_input_key(DwlInput *input, uint16_t keycode, int pressed,
                  char *errbuf, unsigned long errlen);

#endif
