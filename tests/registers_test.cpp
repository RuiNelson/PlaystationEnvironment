// The hardware against the register scripts recorded on Beetle PSX.

#include "support/RegisterScript.hpp"

int main() {
    int failures = 0;
    for (const char *name : {"memory", "interrupts", "dma", "timers"}) {
        HeadlessConsole console;
        failures += replayRegisterScript(console, std::string(TEST_VECTORS_DIR "/") + name + ".regs");
    }
    return failures == 0 ? 0 : 1;
}
