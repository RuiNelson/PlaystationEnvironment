"""Client and server together: plays tests/programs/remote_host.cpp, whose path is in
PLAYSTATION_REMOTE_HOST. Without it these tests are left out."""

from __future__ import annotations

import os
import socket
import subprocess
import tempfile
import time
import unittest
from collections.abc import Callable
from struct import pack, unpack

from playstation_remote import (
    Buttons,
    ErrorCode,
    Pad,
    PlaystationClient,
    RemoteTimeoutError,
    ServerError,
    VoicePhase,
)

HOST = os.environ.get("PLAYSTATION_REMOTE_HOST", "")
FRAMES = 0x80010000
HOTKEY = 0x80010004
BUSY = 0x80010008
STOPPED = 0x8001000C
LAST = 0x80010010
PADS = 0x80011000


def free_port() -> int:
    with socket.socket() as stream:
        stream.bind(("127.0.0.1", 0))
        return int(stream.getsockname()[1])


@unittest.skipUnless(HOST, "PLAYSTATION_REMOTE_HOST is not set")
class ConsoleTests(unittest.TestCase):
    folder: tempfile.TemporaryDirectory[str]
    process: subprocess.Popen[bytes]
    port: int
    first: int  #: the console's frame that undisturbed() begins with

    @classmethod
    def setUpClass(cls) -> None:
        cls.port = free_port()
        cls.folder = tempfile.TemporaryDirectory()
        environment = {**os.environ, "SDL_VIDEODRIVER": "dummy", "SDL_AUDIODRIVER": "dummy"}
        cls.process = subprocess.Popen([HOST, str(cls.port)], cwd=cls.folder.name, env=environment)

    @classmethod
    def tearDownClass(cls) -> None:
        with cls.connect() as client:
            client.trigger_option_hotkey("Q")
        status = cls.process.wait(20)
        cls.folder.cleanup()
        assert status == 0, f"the host ended with status {status}"

    @classmethod
    def connect(cls) -> PlaystationClient:
        for _ in range(400):
            assert cls.process.poll() is None, f"the host ended with status {cls.process.returncode}"
            client = PlaystationClient(port=cls.port)
            try:
                client.connect().ping()
                return client
            except OSError:
                client.close()
                time.sleep(0.05)
        raise AssertionError("cannot connect to the host")

    def setUp(self) -> None:
        self.client = self.connect()
        self.addCleanup(self.client.close)
        self.client.restart_game()
        self.client.wait_memory_changed(FRAMES)

    def pads(self, first: int, last: int) -> list[bytes | None]:
        """What the game got from pad 1 in these frames of the console; None for one that
        it missed, as it can on a busy host."""

        records = [unpack("<8sI", self.client.read_memory(PADS + frame % 512 * 16, 12)) for frame in range(first, last + 1)]
        return [pad if seen == frame else None for frame, (pad, seen) in enumerate(records, first)]

    @staticmethod
    def buttons(pad: bytes) -> int:
        return int(unpack("<H", pad[2:4])[0]) ^ 0xFFFF

    def last_pad(self) -> bytes:
        while True:
            last = self.client.read_value(LAST)
            pad = self.pads(last, last)[0]
            if pad is not None:
                return pad

    def play_frame(self) -> None:
        """Until the game has done all of a frame that began after now."""

        for _ in range(2):
            self.client.wait_memory_changed(FRAMES, timeout_ms=5_000)

    # ── Protocol ─────────────────────────────────────────────────────────────

    def test_framing(self) -> None:
        self.client.close()
        for request in (
            b"\x02\x01\x00\x00" + pack(">II", 1, 0) + b"\x03",  # not a request
            b"\x01\x02\x00\x00" + pack(">II", 1, 0) + b"\x03",  # another version
            b"\x01\x01\x00\x01" + pack(">II", 1, 0) + b"\x03",  # flags
            b"\x01\x01\x00\x00" + pack(">II", 1, 0) + b"\x04",  # no end
            b"\x01\x01\x00\x00" + pack(">II", 1, 0x1000001),  # too long
        ):
            with socket.create_connection(("127.0.0.1", self.port), 5) as stream:
                stream.sendall(request)
                try:
                    self.assertEqual(stream.recv(100), b"")
                except ConnectionResetError:
                    pass  # it left before it had read everything
        with socket.create_connection(("127.0.0.1", self.port), 5) as stream:
            # Two at once, the first one in pieces
            for byte in b"\x01\x01\x00\x00" + pack(">II", 0xDEADBEEF, 0):
                stream.sendall(bytes((byte,)))
            stream.sendall(b"\x03" + b"\x01\x01\x7f\x00" + pack(">II", 2, 1) + b"x\x03")
            expected = b"\x06\x01\x00\x00" + pack(">II", 0xDEADBEEF, 0) + b"\x03"
            answer = b""
            while len(answer) < len(expected) + 14:
                answer += stream.recv(1000)
            self.assertEqual(answer[:13], expected)
            self.assertEqual(answer[13:17], b"\x15\x01\x7f\x00")
            self.assertEqual(answer[25:27], b"\x00\x02")

    def refused(self, command: int, payload: bytes) -> ErrorCode | int:
        with self.assertRaises(ServerError) as caught:
            self.client._request(command, payload)  # type: ignore[arg-type]
        return caught.exception.code

    def test_refusals(self) -> None:
        neutral = b"\0\0\x80\x80\x80\x80"
        for command, payload, code in (
            (0x00, b"x", ErrorCode.MALFORMED_PAYLOAD),
            (0x01, b"\0\0", ErrorCode.MALFORMED_PAYLOAD),
            (0x01, bytes(4), ErrorCode.INVALID_ARGUMENT),
            (0x06, b"\n", ErrorCode.INVALID_ARGUMENT),
            (0x10, neutral * 2 + pack(">II", 0, 5), ErrorCode.INVALID_ARGUMENT),
            (0x12, b"\x01\0\x01\0" + pack(">I", 5), ErrorCode.MALFORMED_PAYLOAD),
            (0x12, b"\x02\0\0\0" + pack(">I", 5), ErrorCode.INVALID_ARGUMENT),
            (0x13, neutral * 2 + pack(">5I", 0, 1, 0, 0, 5), ErrorCode.UNAVAILABLE),
            (0x15, b"\x03\0" + neutral + pack(">I", 1), ErrorCode.INVALID_ARGUMENT),
            (0x20, pack(">II", 0x00800000, 1), ErrorCode.INVALID_ARGUMENT),
            (0x20, pack(">II", 0x807FFFFF, 2), ErrorCode.INVALID_ARGUMENT),
            (0x20, pack(">II", 0x1F800000, 0x401), ErrorCode.INVALID_ARGUMENT),
            (0x21, pack(">I", 0xFFFE0134) + b"x", ErrorCode.INVALID_ARGUMENT),
            (0x22, pack(">IB3xI", 0x80010001, 2, 5), ErrorCode.INVALID_ARGUMENT),
            (0x23, pack(">IB3xIII", 0x80010000, 1, 0x100, 1, 5), ErrorCode.INVALID_ARGUMENT),
            (0x32, pack(">4H", 1, 0, 1024, 1), ErrorCode.INVALID_ARGUMENT),
            (0x35, pack(">II", 0x7FFFF, 2), ErrorCode.INVALID_ARGUMENT),
            (0x42, pack(">H2xI", 263, 100), ErrorCode.INVALID_ARGUMENT),
        ):
            with self.subTest(command=command, payload=payload):
                self.assertEqual(self.refused(command, payload), code)

    # ── The game ─────────────────────────────────────────────────────────────

    def test_restart_and_uptime(self) -> None:
        self.client.write_value(0x80020000, 1)
        self.client.wait_vsync(30)
        self.assertGreater(self.client.get_game_uptime_frames(), 29)
        self.assertGreater(self.client.get_game_uptime_ms(), 300)
        self.client.set_lockstep(True)
        self.client.restart_game()
        self.assertLess(self.client.get_game_uptime_ms(), 5000)
        self.assertEqual(self.client.read_value(0x80020000), 0)
        self.client.wait_vsync()  # out of lockstep

    def test_shared_data(self) -> None:
        self.client.set_execution_data(b"\x01\x02\x03")
        self.play_frame()
        self.assertEqual(self.client.get_execution_data(), b"\x01\x02\x03")
        self.assertEqual(self.client.get_game_data(), b"\x03\x02\x01")
        self.client.set_execution_data(b"")
        self.play_frame()
        self.assertEqual(self.client.get_game_data(), b"")
        flags = self.client.get_flags()
        self.assertEqual([n for n in range(1024) if self.client.flag_set(flags, n)], [0, 1023])

    def test_hotkey(self) -> None:
        self.client.trigger_option_hotkey("L")
        self.assertEqual(self.client.read_value(HOTKEY), ord("l"))
        self.client.trigger_option_hotkey("7")
        self.assertEqual(self.client.read_value(HOTKEY), ord("7"))

    # ── Pads ─────────────────────────────────────────────────────────────────

    def undisturbed(self, play: Callable[[], int]) -> list[int]:
        """What was held on pad 1 from the frame before ``play()`` until the one that it
        gives. Tries again when the game missed a frame meanwhile."""

        for _ in range(20):
            start = self.client.get_game_uptime_frames()
            end = play()
            while self.client.read_value(LAST) < end:
                self.client.wait_vsync()
            pads = self.pads(start + 1, end)
            if None not in pads:
                self.first = start + 1
                return [self.buttons(pad) for pad in pads if pad is not None]
        self.skipTest("the host is too busy: the game misses frames")

    def test_press(self) -> None:
        def play() -> int:
            self.client.press_buttons(Buttons.CROSS | Buttons.UP, frames=5)
            return self.client.get_game_uptime_frames() + 2

        held = self.undisturbed(play)
        first = held.index(0x4010)
        self.assertEqual(held[first : first + 6], [0x4010] * 5 + [0])
        self.assertEqual(sum(held), 5 * 0x4010)

    def test_hold_and_queue(self) -> None:
        end = last = 0

        def play() -> int:
            nonlocal end, last
            self.client.hold_buttons(Buttons.LEFT)
            end = self.client.queue_press_buttons(1, Buttons.SQUARE, frames=20)
            self.client.wait_vsync()  # it has begun; one that only waits would be replaced
            last = self.client.queue_press_buttons(1, Buttons.CIRCLE, frames=2)
            self.client.hold_buttons(Buttons.RIGHT)
            while self.client.get_game_uptime_frames() < last + 2:
                self.client.wait_vsync()
            self.client.release_buttons()
            return self.client.get_game_uptime_frames() + 2

        held = self.undisturbed(play)
        self.assertEqual(last, end + 3)
        at = end - self.first  # of the first frame without the press
        self.assertEqual(held[at - 20 : at], [int(Buttons.SQUARE)] * 20)
        self.assertEqual(held[at : at + 4], [int(Buttons.RIGHT), *[int(Buttons.CIRCLE)] * 2, int(Buttons.RIGHT)])
        self.assertEqual(held[-1], 0)

    def test_sticks(self) -> None:
        self.assertEqual(self.last_pad()[0], 0x41)
        # The default pad is a DualShock; its Analog button turns the sticks on.
        self.client.press_analog()
        self.client.hold_buttons(Pad(Buttons.R3, left=(10, 20), right=(30, 40)))
        self.play_frame()
        kind, _, low, high, *sticks = self.last_pad()
        self.assertEqual(kind, 0x73)
        self.assertEqual((high << 8 | low) ^ 0xFFFF, Buttons.R3)
        self.assertEqual(sticks, [30, 40, 10, 20])  # the right one comes first

    def test_client_leaves(self) -> None:
        self.client.hold_buttons(Buttons.START)
        self.play_frame()
        self.assertEqual(self.buttons(self.last_pad()), Buttons.START)
        self.client.set_lockstep(True)
        self.client.close()
        self.client.connect()
        self.play_frame()  # it goes on, with nothing held
        self.assertEqual(self.buttons(self.last_pad()), 0)
        # In the middle of a wait, too: the server is free again at once.
        with socket.create_connection(("127.0.0.1", self.port), 5):
            pass
        self.client.close()
        with socket.create_connection(("127.0.0.1", self.port), 5) as stream:
            stream.sendall(b"\x01\x01\x40\x00" + pack(">IIII", 1, 8, 1_000_000, 60_000) + b"\x03")
            time.sleep(0.1)
        began = time.monotonic()
        self.client.connect().ping()
        self.assertLess(time.monotonic() - began, 3)

    # ── Lockstep ─────────────────────────────────────────────────────────────

    def lockstep(self) -> None:
        self.client.set_lockstep(True)
        frame, game = self.client.get_game_uptime_frames(), self.client.read_value(FRAMES)
        time.sleep(0.1)
        self.assertEqual(self.client.get_game_uptime_frames(), frame)
        with self.assertRaises(RemoteTimeoutError):
            self.client.wait_vsync(timeout_ms=100)

        step = self.client.step_input(Buttons.CROSS, held_frames=2, total_frames=5, address=FRAMES, length=4)
        self.assertEqual(step.frame, frame + 5)
        self.assertEqual(unpack("<I", step.memory)[0], game + 5)
        pads = [pad and self.buttons(pad) for pad in self.pads(frame + 1, frame + 5)]
        self.assertEqual(pads, [0x4000] * 2 + [0] * 3)
        step = self.client.step_input(Buttons.CROSS)
        self.assertEqual((step.frame, len(step.memory)), (frame + 6, 0x200000))
        self.assertEqual(self.buttons(self.last_pad()), 0x4000)
        for more in range(20):
            step = self.client.step_input(address=FRAMES, length=4)
            self.assertEqual(unpack("<I", step.memory)[0], game + 7 + more)
            # The last finished picture is the one the game drew a frame before.
            self.assertEqual(self.client.read_framebuffer().pixel(150, 100)[0] >> 3, ((game + 6 + more) & 0xFF) >> 3)
        self.client.set_lockstep(False)
        self.client.wait_vsync(3)

    def test_lockstep(self) -> None:
        self.lockstep()

    def test_lockstep_with_busy_loop(self) -> None:
        self.client.write_value(BUSY, 1)
        self.lockstep()

    # ── Memory ───────────────────────────────────────────────────────────────

    def test_memory(self) -> None:
        data = bytes(range(256)) * 5
        self.client.write_memory(0x80020001, data)
        self.assertEqual(self.client.read_memory(0x00020000, 1282), b"\0" + data + b"\0")
        self.assertEqual(self.client.read_memory(0xA0220001, 4), data[:4])  # another segment, a mirror
        self.client.write_memory(0x1F8003FC, b"abcd")
        self.assertEqual(self.client.read_value(0x1F8003FC), 0x64636261)
        self.assertEqual(self.client.read_memory(0x80000000, 0x200000)[0x20001:0x20011], data[:16])
        self.assertEqual(self.client.read_memory(0x80020000, 0), b"")
        # Registers, in one access each
        self.client.write_value(0x1F801074, 0x1, 4)
        self.assertEqual(self.client.read_value(0x1F801074), 1)
        self.client.write_value(0x1F801128, 0x1234, 2)
        self.assertEqual(self.client.read_value(0x1F801128, 2), 0x1234)

    def test_memory_waits(self) -> None:
        value = self.client.read_value(FRAMES)
        self.assertGreater(self.client.wait_memory_changed(FRAMES), value)
        self.assertEqual(self.client.wait_memory_equals(FRAMES, 0, mask=7) & 7, 0)
        self.assertEqual(self.client.wait_memory_equals(FRAMES + 3, 0, width=1), 0)
        with self.assertRaises(RemoteTimeoutError):
            self.client.wait_memory_changed(0x80030000, timeout_ms=50)

    # ── Hardware ─────────────────────────────────────────────────────────────

    def test_gpu(self) -> None:
        state = self.client.read_gpu_state()
        self.assertEqual((state.display_x, state.display_y, state.display_width, state.display_height), (64, 16, 320, 240))
        self.assertTrue(state.display_enabled)
        self.assertFalse(state.true_color or state.interlaced or state.pal or state.odd_field)
        self.assertEqual(state.lines_per_frame, 263)
        self.assertLess(state.line, 263)
        self.assertEqual((state.draw_left, state.draw_top, state.draw_right, state.draw_bottom), (64, 16, 383, 255))
        self.assertEqual((state.draw_offset_x, state.draw_offset_y), (100, -3))
        self.assertEqual(state.drawing[2], 16 << 10 | 64)
        self.assertEqual(state.display, (16 << 10 | 64, 0xC60260, 0x040010, 1))
        self.assertEqual(state.status >> 16 & 7, 2)  # 320 wide
        block = self.client.read_vram(511, 500, 3, 2)
        self.assertEqual([block.color(x, 1) for x in range(3)], [(0, 0, 0), (6, 4, 2), (6, 4, 2)])
        self.assertEqual(len(self.client.read_vram().data), 1 << 20)
        picture = self.client.read_framebuffer()
        self.assertEqual(picture.height, 240)
        self.assertEqual(picture.pixel(150, 100)[1:], (0, 0))
        with tempfile.TemporaryDirectory() as folder:
            picture.save_ppm(os.path.join(folder, "picture.ppm"))
            self.assertEqual(os.path.getsize(os.path.join(folder, "picture.ppm")), 15 + len(picture.rgb))

    def test_gte(self) -> None:
        state = self.client.read_gte()
        self.assertEqual(state.data[0], 0x12345678)
        self.assertEqual(state.control[5], 0x05050505)
        self.client.set_lockstep(True)
        self.assertEqual(self.client.read_gte().data[0], 0x12345678)

    def test_spu(self) -> None:
        self.play_frame()
        state = self.client.read_spu_state()
        self.assertEqual(state.register(0x1F801DAA), 0xC010)
        self.assertEqual((state.voices[3].start, state.voices[3].pitch), (0x1000, 0x0800))
        self.assertEqual(state.voices[3].phase, VoicePhase.RELEASE)
        self.assertEqual(self.client.read_sound_ram(0x1000, 5), b"\xef\xbe\x34\x12\0")
        self.assertEqual(self.client.read_sound_ram(0x1001, 2), b"\xbe\x34")
        self.assertEqual(len(self.client.read_sound_ram()), 0x80000)

    def test_stopped_program(self) -> None:
        """As at a breakpoint: everything but the GTE can still be looked at."""

        self.client.write_value(STOPPED, 1)
        time.sleep(0.2)
        frame = self.client.get_game_uptime_frames()
        self.assertEqual(self.client.read_framebuffer().height, 240)
        self.client.read_gpu_state()
        self.client.read_value(0x1F801070)  # which must not let the clock go on
        time.sleep(0.1)
        self.assertLessEqual(self.client.get_game_uptime_frames(), frame + 1)
        with self.assertRaises(RemoteTimeoutError):
            self.client.read_gte(timeout_ms=100)
        self.client.write_value(STOPPED, 0)
        self.client.wait_vsync(2)
        self.assertEqual(self.client.read_gte().data[0], 0x12345678)

    # ── Time ─────────────────────────────────────────────────────────────────

    def test_waits(self) -> None:
        frame = self.client.get_game_uptime_frames()
        began = time.monotonic()
        self.client.wait_vsync(30)
        took = time.monotonic() - began
        self.assertGreaterEqual(self.client.get_game_uptime_frames(), frame + 30)
        self.assertGreater(took, 0.4)
        began = time.monotonic()
        self.client.wait_hsync_count(263 * 6)  # six frames, a tenth of a second
        self.assertGreater(time.monotonic() - began, 0.08)
        self.client.wait_hsync_reach_line(100)


if __name__ == "__main__":
    unittest.main()
