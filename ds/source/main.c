// DS client, first stage: the link core and the buttons. No Wi-Fi yet, so nothing feeds the link.
#include <nds.h>
#include <stdio.h>
#include "joy.h"

int main(void) {
    static Joy joy;
    consoleDemoInit();
    joy_init(&joy, "G4SE", 0, (const uint8_t[4]){ 0 });
    printf("Four Swords DS client\nNo link yet.\n");
    while (pmMainLoop()) {
        swiWaitForVBlank();
        scanKeys();
        joy_set_input(&joy, keysHeld(), 0, 1);
        printf("\x1b[4;0Hkey word %08lx  status %02x\n", (unsigned long)joy.keyword, joy_status(&joy));
    }
    return 0;
}
