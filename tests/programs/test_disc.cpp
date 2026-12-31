// Writes the disc of tests/support/TestDisc.hpp, for tools/beetle/record.py.
//
//   playstation_environment_test_disc FOLDER [PROGRAM.exe]
//   playstation_environment_test_disc --xa FILE.xa
//   playstation_environment_test_disc --str FILE.str
//
// --xa writes only its sound file, 2336 bytes a sector as disc tools want them, and
// with unused sound in place of the data in between. --str writes the video of
// tests/support/TestVideo.hpp in the same way.

#include "support/TestDisc.hpp"
#include "support/TestVideo.hpp"

#include <cstdio>
#include <iterator>

int main(int argc, char **argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s FOLDER [PROGRAM.exe] | --xa FILE.xa | --str FILE.str\n", argv[0]);
        return 2;
    }
    if (std::string_view(argv[1]) == "--str" && argc == 3) {
        std::ofstream out(argv[2], std::ios::binary);
        for (const TestDisc::Sector &sector : TestVideo::make())
            out.write(reinterpret_cast<const char *>(&sector[16]), 2336);
        return out ? 0 : 1;
    }
    if (std::string_view(argv[1]) == "--xa" && argc == 3) {
        std::ofstream out(argv[2], std::ios::binary);
        for (int number = TestDisc::kSound; number < TestDisc::kSound + TestDisc::kSoundSectors; ++number) {
            TestDisc::Sector sector = TestDisc::xaSector(number);
            if ((sector[18] & 4) == 0)
                sector = TestDisc::blank(number, {1, 0xFF, 0x64, 0x01});
            out.write(reinterpret_cast<const char *>(&sector[16]), 2336);
        }
        return out ? 0 : 1;
    }
    std::vector<p_byte> program;
    if (argc > 2) {
        std::ifstream in(argv[2], std::ios::binary);
        program.assign(std::istreambuf_iterator<char>(in), {});
        if (program.empty() || program.size() > TestDisc::kProgramSectors * 2048) {
            std::fprintf(stderr, "cannot read %s, or it is too big\n", argv[2]);
            return 1;
        }
    }
    std::printf("%s\n", TestDisc::make(argv[1], "test", program).c_str());
}
