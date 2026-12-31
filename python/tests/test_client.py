"""The client alone, against a server that is only a script."""

from __future__ import annotations

import socket
import threading
import unittest
from collections.abc import Callable
from struct import pack, unpack

from playstation_remote import (
    Buttons,
    ConnectionClosedError,
    ErrorCode,
    Pad,
    PlaystationClient,
    ProtocolError,
    RemoteTimeoutError,
    ServerError,
)

Answer = Callable[[int, int, bytes], bytes]


def receive(stream: socket.socket, count: int) -> bytes:
    data = b""
    while len(data) < count:
        chunk = stream.recv(count - len(data))
        if not chunk:
            raise EOFError
        data += chunk
    return data


def ack(payload: bytes = b"", marker: int = 0x06) -> Answer:
    return lambda command, request, _: (
        pack(">BBBBII", marker, 1, command, 0, request, len(payload)) + payload + b"\x03"
    )


class Script:
    """Answers one request after the other as told, and keeps what was asked."""

    def __init__(self, *answers: Answer) -> None:
        near, self.far = socket.socketpair()
        self.client = PlaystationClient.from_socket(near, io_timeout=2.0)
        self.asked: list[tuple[int, bytes]] = []
        self.answers = answers
        self.thread = threading.Thread(target=self.serve, daemon=True)

    def serve(self) -> None:
        with self.far:
            for answer in self.answers:
                marker, version, command, flags, request, size = unpack(">BBBBII", receive(self.far, 12))
                payload = receive(self.far, size)
                assert (marker, version, flags, receive(self.far, 1)) == (1, 1, 0, b"\x03")
                self.asked.append((command, payload))
                self.far.sendall(answer(command, request, payload))

    def __enter__(self) -> Script:
        self.thread.start()
        return self

    def __exit__(self, *_: object) -> None:
        self.client.close()
        self.thread.join(2)


class ClientTests(unittest.TestCase):
    def test_payloads(self) -> None:
        with Script(ack(), ack(), ack(pack(">Q", 7)), ack(pack(">Q", 9) + b"abcd"), ack(b"\x78\x56\x34\x12"), ack()) as script:
            client = script.client
            client.press_buttons(Buttons.CROSS | Buttons.UP, frames=3, timeout_ms=99)
            client.hold_buttons(Pad(Buttons.L1, left=(0, 255)), Pad(right=(1, 2)))
            self.assertEqual(client.queue_press_buttons(2, Buttons.START, frames=4), 7)
            step = client.step_input(held_frames=1, total_frames=2, address=0x80010000, length=4, timeout_ms=5)
            self.assertEqual((step.frame, step.memory), (9, b"abcd"))
            self.assertEqual(client.read_value(0x80010000), 0x12345678)
            client.write_value(0x80010002, 0xABCD, width=2)
        middle = b"\x80\x80\x80\x80"
        self.assertEqual(
            script.asked,
            [
                (0x10, b"\x40\x10" + middle + b"\0\0" + middle + pack(">II", 3, 99)),
                (0x14, b"\x04\x00\x00\xff\x80\x80" + b"\0\0\x80\x80\x01\x02"),
                (0x15, b"\x02\0" + b"\0\x08" + middle + pack(">I", 4)),
                (0x13, (b"\0\0" + middle) * 2 + pack(">5I", 1, 2, 0x80010000, 4, 5)),
                (0x20, pack(">II", 0x80010000, 4)),
                (0x21, pack(">I", 0x80010002) + b"\xcd\xab"),
            ],
        )

    def test_refusals(self) -> None:
        with Script(ack(b"\0\x03too late", 0x15), ack(b"\0\x05", 0x15), ack(b"\0\x63", 0x15), ack()) as script:
            with self.assertRaises(RemoteTimeoutError) as late:
                script.client.wait_vsync()
            self.assertIsInstance(late.exception, TimeoutError)
            self.assertEqual(late.exception.message, "too late")
            with self.assertRaises(ServerError) as refused:
                script.client.ping()
            self.assertEqual(refused.exception.code, ErrorCode.UNAVAILABLE)
            with self.assertRaises(ServerError) as unknown:
                script.client.ping()
            self.assertEqual(unknown.exception.code, 0x63)
            script.client.ping()  # it goes on

    def test_broken_answers(self) -> None:
        broken: list[Answer] = [
            lambda command, request, _: pack(">BBBBII", 6, 2, command, 0, request, 0) + b"\x03",
            lambda command, request, _: pack(">BBBBII", 7, 1, command, 0, request, 0) + b"\x03",
            lambda command, request, _: pack(">BBBBII", 6, 1, command, 0, request + 1, 0) + b"\x03",
            lambda command, request, _: pack(">BBBBII", 6, 1, command + 1, 0, request, 0) + b"\x03",
            lambda command, request, _: pack(">BBBBII", 6, 1, command, 0, request, 0) + b"\x04",
        ]
        for answer in broken:
            with Script(answer) as script:
                with self.assertRaises(ProtocolError):
                    script.client.ping()
                self.assertFalse(script.client.connected)
        with Script(lambda *_: b"\x06\x01") as script:
            with self.assertRaises(ConnectionClosedError):
                script.client.ping()
        for size in (0, 7, 9):
            with Script(ack(bytes(size))) as script:
                with self.assertRaises(ProtocolError):
                    script.client.get_game_uptime_ms()
        for method in ("read_framebuffer", "read_gpu_state", "read_gte", "read_spu_state", "get_flags"):
            with Script(ack(bytes(5))) as script:
                with self.assertRaises(ProtocolError):
                    getattr(script.client, method)()

    def test_arguments(self) -> None:
        client = PlaystationClient()
        wrong: list[Callable[[], object]] = [
            lambda: PlaystationClient(port=0),
            lambda: Pad(0x10000),
            lambda: Pad(left=(0, 256)),
            lambda: client.press_buttons(frames=0),
            lambda: client.queue_press_buttons(3, 0),
            lambda: client.step_input(held_frames=3, total_frames=2),
            lambda: client.read_memory(-1, 4),
            lambda: client.read_memory(0xFFFFFFFF, 2),
            lambda: client.read_value(0x80010001, 4),
            lambda: client.write_value(0x80010000, 256, 1),
            lambda: client.wait_memory_equals(0x80010000, 256, width=1),
            lambda: client.read_vram(1000, 0, 25, 1),
            lambda: client.read_sound_ram(0x80000, 1),
            lambda: client.trigger_option_hotkey("ab"),
            lambda: client.wait_vsync(timeout_ms=0),
        ]
        for index, call in enumerate(wrong):
            with self.subTest(index), self.assertRaises(ValueError):
                call()
        with self.assertRaises(ConnectionError):
            client.ping()


if __name__ == "__main__":
    unittest.main()
