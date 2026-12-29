#include "girisys/girisys.h"

int main(void) {
    giri_sys_display_state_t disp;
    if (giri_sys_query_display_state(&disp) != GIRI_SYS_OK) {
        return 1;
    }
    return (disp.x11_available && disp.compositor_active) ? 0 : 1;
}
