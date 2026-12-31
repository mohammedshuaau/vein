// Dragging something out of Vein. Under Wayland and X11 alike a drag has to come from the connection that got the press of the button, with the mark of that
// press. That connection belongs to Blood, which hands out neither.
#include "vein_linux.h"

int32_t vein_drag_out(uint32_t kind, const uint8_t *data, size_t n) { (void)kind; (void)data; (void)n; return -2; }
