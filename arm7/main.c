// Minimal ARM7 core: input, touch, clock, power. No sound or wifi.
#include <nds.h>
static volatile bool quit = false;
static void power(void) { quit = true; }
static void vbl(void) { inputGetAndSend(); }
int main(void)
{
    enableSound(); readUserSettings(); ledBlink(0); touchInit();
    irqInit(); fifoInit(); systemCounterSetup();
    installSoundFIFO(); installSystemFIFO();
    setPowerButtonCB(power);
    initClockIRQSystemTask();
    irqSet(IRQ_VBLANK, vbl); irqEnable(IRQ_VBLANK);
    while (!quit) cothread_yield_irq(IRQ_VBLANK);
    return 0;
}
