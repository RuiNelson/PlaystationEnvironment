// The hardware against the register scripts recorded on Beetle PSX, or against
// the scripts given as arguments.

#include "support/RegisterScript.hpp"

int main(int argc, char **argv) {
    int failures = 0;
    for (int i = 1; i < argc; ++i) {
        HeadlessConsole console;
        failures += replayRegisterScript(console, argv[i]);
    }
    if (argc > 1)
        return failures == 0 ? 0 : 1;
    for (const char *name : {"memory", "interrupts", "dma", "timers", "gpu", "gpu_flat", "gpu_shaded", "gpu_upright",
                             "gpu_textured", "gpu_windows", "gpu_rectangles", "gpu_lines", "gpu_blending", "gpu_copies", "gte", "serial",
                             "pad_digital", "pad_digital_held", "pad_analog", "pad_analog_held", "card", "spu", "spu_samples", "spu_envelopes",
                             "spu_sweeps", "spu_modulation", "spu_reverb", "cd", "cd_read", "cd_audio", "cd_audio_mixed",
                             "cd_xa_0", "cd_xa_2", "cd_xa_4", "cd_xa_pause", "mdec", "mdec_colour", "mdec_colour_wild", "mdec_mono",
                             "mdec_mono_wild"}) {
        HeadlessConsole console;
        failures += replayRegisterScript(console, std::string(TEST_VECTORS_DIR "/") + name + ".regs");
    }
    return failures == 0 ? 0 : 1;
}
