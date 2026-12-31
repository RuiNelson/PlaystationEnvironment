"""Synchronous client for the TCP server of PlaystationEnvironment."""

from __future__ import annotations

import socket
import threading
from struct import pack, unpack
from types import TracebackType
from typing import Type, TypeVar

from ._protocol import (
    ACK,
    ETX,
    HEADER,
    MAX_PAYLOAD,
    NAK,
    SOH,
    VERSION,
    Command,
    decode_framebuffer,
    decode_gpu_state,
    decode_gte,
    decode_spu_state,
    expect_size,
)
from .exceptions import ConnectionClosedError, ErrorCode, ProtocolError, RemoteTimeoutError, ServerError
from .models import VRAM, Buttons, Framebuffer, GPUState, GTEState, Pad, SPUState, StepResult

ClientT = TypeVar("ClientT", bound="PlaystationClient")

FLAG_BYTES = 128
RAM_START = 0x80000000
RAM_SIZE = 0x200000


class PlaystationClient:
    """A connection to a running ``PlaystationEnvironment``.

    Several threads may use it, but their requests go one after the other: the server
    carries out one at a time, for one client at a time.
    """

    def __init__(
        self,
        host: str = "127.0.0.1",
        port: int = 6970,
        *,
        connect_timeout: float = 5.0,
        io_timeout: float | None = 10.0,
    ) -> None:
        if not host:
            raise ValueError("host must not be empty")
        if not 1 <= port <= 65_535:
            raise ValueError("port must be in 1..65535")
        if connect_timeout <= 0 or (io_timeout is not None and io_timeout <= 0):
            raise ValueError("timeouts must be positive")
        self.host = host
        self.port = port
        self.connect_timeout = connect_timeout
        self.io_timeout = io_timeout
        self._socket: socket.socket | None = None
        self._request_id = 0
        self._lock = threading.Lock()

    @classmethod
    def from_socket(cls: Type[ClientT], stream: socket.socket, *, io_timeout: float | None = 10.0) -> ClientT:
        """Uses a socket that is connected already, and closes it in the end."""

        client = cls(io_timeout=io_timeout)
        client._socket = stream
        stream.settimeout(io_timeout)
        return client

    # ── Connection ───────────────────────────────────────────────────────────

    @property
    def connected(self) -> bool:
        return self._socket is not None

    def connect(self: ClientT) -> ClientT:
        with self._lock:
            if self._socket is None:
                stream = socket.create_connection((self.host, self.port), self.connect_timeout)
                stream.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                stream.settimeout(self.io_timeout)
                self._socket = stream
        return self

    def close(self) -> None:
        """Closes the connection. What it held or stopped is let go."""

        with self._lock:
            self._drop()

    def _drop(self) -> None:
        stream, self._socket = self._socket, None
        if stream is not None:
            try:
                stream.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            stream.close()

    def __enter__(self: ClientT) -> ClientT:
        return self.connect()

    def __exit__(
        self,
        exception_type: type[BaseException] | None,
        exception: BaseException | None,
        traceback: TracebackType | None,
    ) -> None:
        self.close()

    @staticmethod
    def _receive(stream: socket.socket, count: int) -> bytes:
        data = bytearray(count)
        view = memoryview(data)
        offset = 0
        while offset < count:
            received = stream.recv_into(view[offset:])
            if received == 0:
                raise ConnectionClosedError("the server closed the connection during a response")
            offset += received
        return bytes(data)

    def _request(self, command: Command, payload: bytes = b"", *, timeout_ms: int | None = None) -> bytes:
        """``timeout_ms`` is what the server was told; the socket waits a little longer."""

        if len(payload) > MAX_PAYLOAD:
            raise ValueError(f"payload exceeds the protocol's limit of {MAX_PAYLOAD} bytes")
        with self._lock:
            stream = self._socket
            if stream is None:
                raise ConnectionError("client is not connected; call connect() or use a with block")
            self._request_id = request_id = (self._request_id + 1) & 0xFFFFFFFF
            if self.io_timeout is not None:
                stream.settimeout(max(self.io_timeout, (timeout_ms or 0) / 1000 + 1))
            try:
                stream.sendall(
                    HEADER.pack(SOH, VERSION, command, 0, request_id, len(payload)) + payload + bytes((ETX,))
                )
                marker, version, answered, flags, answered_id, size = HEADER.unpack(
                    self._receive(stream, HEADER.size)
                )
                if version != VERSION or flags != 0 or marker not in (ACK, NAK) or size > MAX_PAYLOAD:
                    raise ProtocolError("the response has an unknown format")
                if answered != command or answered_id != request_id:
                    raise ProtocolError("the response belongs to another request")
                response = self._receive(stream, size)
                if self._receive(stream, 1)[0] != ETX:
                    raise ProtocolError("the response does not end where it should")
            except (OSError, ProtocolError, ConnectionClosedError):
                self._drop()  # what comes next could not be told apart from this answer
                raise
        if marker == NAK:
            if len(response) < 2:
                raise ProtocolError("the refusal has no error code")
            code = int(unpack(">H", response[:2])[0])
            error = RemoteTimeoutError if code == ErrorCode.TIMEOUT else ServerError
            raise error(code, response[2:].decode("utf-8", errors="replace"), command=command, request_id=request_id)
        return response

    # ── Checks ───────────────────────────────────────────────────────────────

    @staticmethod
    def _positive(value: int, label: str) -> int:
        if not isinstance(value, int) or not 0 < value <= 0xFFFFFFFF:
            raise ValueError(f"{label} must be a positive 32-bit integer")
        return value

    @staticmethod
    def _range(address: int, length: int) -> None:
        if not isinstance(address, int) or not isinstance(length, int) or address < 0 or length < 0:
            raise ValueError("address and length must be non-negative integers")
        if address + length > 1 << 32:
            raise ValueError("the range must fit 32-bit addresses")
        if length > MAX_PAYLOAD - 8:
            raise ValueError("the range exceeds the protocol's limit")

    @staticmethod
    def _width(address: int, width: int) -> None:
        if width not in (1, 2, 4):
            raise ValueError("width must be 1, 2 or 4")
        if address % width:
            raise ValueError("address must be a multiple of width")

    @staticmethod
    def _pad(pad: Pad | Buttons | int) -> bytes:
        if not isinstance(pad, Pad):
            pad = Pad(pad)
        return pack(">H4B", int(pad.buttons), *pad.left, *pad.right)

    @staticmethod
    def _player(player: int) -> int:
        if player not in (1, 2):
            raise ValueError("player must be 1 or 2")
        return player

    def _frames_timeout(self, frames: int, timeout_ms: int | None) -> int:
        return self._positive(frames * 50 + 1_000 if timeout_ms is None else timeout_ms, "timeout_ms")

    def _u64(self, command: Command, payload: bytes = b"") -> int:
        response = self._request(command, payload)
        expect_size(response, 8, command.name)
        return int(unpack(">Q", response)[0])

    # ── The game ─────────────────────────────────────────────────────────────

    def ping(self) -> None:
        self._request(Command.PING)

    def restart_game(self, *, timeout_ms: int = 5_000) -> None:
        """Turns the console off and on. Returns once the game's ``run()`` has begun
        again. The connection stays, and lockstep ends."""

        timeout_ms = self._positive(timeout_ms, "timeout_ms")
        self._request(Command.RESTART_GAME, pack(">I", timeout_ms), timeout_ms=timeout_ms)

    def get_game_uptime_ms(self) -> int:
        """Milliseconds since the game was started or restarted."""

        return self._u64(Command.GET_GAME_UPTIME)

    def get_game_uptime_frames(self) -> int:
        """VBlanks since the game was started or restarted."""

        return self._u64(Command.GET_GAME_UPTIME_FRAMES)

    def get_execution_data(self) -> bytes:
        """The buffer that this client writes for the game, or the game changed."""

        return self._request(Command.GET_EXECUTION_DATA)

    def set_execution_data(self, data: bytes | bytearray | memoryview) -> None:
        self._request(Command.SET_EXECUTION_DATA, bytes(data))

    def get_game_data(self) -> bytes:
        """The buffer that the game writes for its clients."""

        return self._request(Command.GET_GAME_DATA)

    def get_flags(self) -> bytes:
        """1024 flags that the game sets, in 128 bytes; see :meth:`flag_set`."""

        response = self._request(Command.GET_FLAGS)
        expect_size(response, FLAG_BYTES, "flags")
        return response

    @staticmethod
    def flag_set(flags: bytes, index: int) -> bool:
        """Whether a flag (0-1023) is set in what :meth:`get_flags` gave."""

        if not 0 <= index < FLAG_BYTES * 8:
            raise ValueError("flag index must be in 0..1023")
        return bool(flags[index // 8] >> (index % 8) & 1)

    def trigger_option_hotkey(self, key: str) -> None:
        """Does what Alt/Option and this key do in the game, if anything."""

        if len(key) != 1 or not key.isascii() or not key.isprintable():
            raise ValueError("key must be one printable ASCII character")
        self._request(Command.TRIGGER_OPTION_HOTKEY, key.encode("ascii"))

    # ── Pads ─────────────────────────────────────────────────────────────────

    def press_buttons(
        self,
        player1: Pad | Buttons | int = Buttons.NONE,
        player2: Pad | Buttons | int = Buttons.NONE,
        *,
        frames: int = 1,
        timeout_ms: int | None = None,
    ) -> None:
        """Holds this for exactly ``frames`` frames from the next VBlank on, and returns
        when it is let go."""

        frames = self._positive(frames, "frames")
        timeout_ms = self._frames_timeout(frames, timeout_ms)
        self._request(
            Command.PRESS_BUTTONS,
            self._pad(player1) + self._pad(player2) + pack(">II", frames, timeout_ms),
            timeout_ms=timeout_ms,
        )

    def queue_press_buttons(self, player: int, pad: Pad | Buttons | int, *, frames: int = 1) -> int:
        """The same for one player, without waiting: gives the frame (as in
        :meth:`get_game_uptime_frames`) from which it is let go.

        Meanwhile it takes the place of what :meth:`hold_buttons` holds. A press queued
        while another one is held starts one frame after that; of those that wait only
        the newest is kept.
        """

        frames = self._positive(frames, "frames")
        return self._u64(
            Command.QUEUE_PRESS_BUTTONS, pack(">Bx", self._player(player)) + self._pad(pad) + pack(">I", frames)
        )

    def hold_buttons(
        self, player1: Pad | Buttons | int = Buttons.NONE, player2: Pad | Buttons | int = Buttons.NONE
    ) -> None:
        """Holds this until something else is held, pressed or released."""

        self._request(Command.HOLD_BUTTONS, self._pad(player1) + self._pad(player2))

    def release_buttons(self) -> None:
        """Lets everything go, and forgets queued presses."""

        self._request(Command.RELEASE_BUTTONS)

    def press_analog(self, player: int = 1) -> None:
        """Presses the Analog button of a DualShock, which turns its sticks on or off.
        Nothing happens if the game has locked it."""

        self._request(Command.PRESS_ANALOG, bytes((self._player(player),)))

    # ── Lockstep ─────────────────────────────────────────────────────────────

    def set_lockstep(self, enabled: bool, *, timeout_ms: int = 5_000) -> None:
        """Stops the console at the next VBlank, or lets it go on."""

        timeout_ms = self._positive(timeout_ms, "timeout_ms")
        self._request(Command.SET_LOCKSTEP, pack(">?3xI", enabled, timeout_ms), timeout_ms=timeout_ms)

    def step_input(
        self,
        player1: Pad | Buttons | int = Buttons.NONE,
        player2: Pad | Buttons | int = Buttons.NONE,
        *,
        held_frames: int | None = None,
        total_frames: int = 1,
        address: int = RAM_START,
        length: int = RAM_SIZE,
        timeout_ms: int | None = None,
    ) -> StepResult:
        """In lockstep, goes on for ``total_frames`` frames with the pads held for the
        first ``held_frames`` of them; all by default. Gives the memory from ``address``
        on as it is then: all of RAM unless told otherwise."""

        total_frames = self._positive(total_frames, "total_frames")
        held_frames = total_frames if held_frames is None else held_frames
        if not 0 <= held_frames <= total_frames:
            raise ValueError("held_frames must be in 0..total_frames")
        self._range(address, length)
        timeout_ms = self._frames_timeout(total_frames, timeout_ms)
        response = self._request(
            Command.STEP_INPUT,
            self._pad(player1)
            + self._pad(player2)
            + pack(">5I", held_frames, total_frames, address, length, timeout_ms),
            timeout_ms=timeout_ms,
        )
        expect_size(response, 8 + length, "lockstep")
        return StepResult(int(unpack(">Q", response[:8])[0]), response[8:])

    # ── Memory ───────────────────────────────────────────────────────────────

    def read_memory(self, address: int, length: int) -> bytes:
        self._range(address, length)
        response = self._request(Command.READ_MEMORY, pack(">II", address, length))
        expect_size(response, length, "memory")
        return response

    def write_memory(self, address: int, data: bytes | bytearray | memoryview) -> None:
        raw = bytes(data)
        self._range(address, len(raw))
        self._request(Command.WRITE_MEMORY, pack(">I", address) + raw)

    def read_value(self, address: int, width: int = 4) -> int:
        """An unsigned number, in one access as a program would make it."""

        self._width(address, width)
        return int.from_bytes(self.read_memory(address, width), "little")

    def write_value(self, address: int, value: int, width: int = 4) -> None:
        self._width(address, width)
        if not 0 <= value < 1 << (8 * width):
            raise ValueError("value does not fit width")
        self.write_memory(address, value.to_bytes(width, "little"))

    def wait_memory_changed(self, address: int, *, width: int = 4, timeout_ms: int = 1_000) -> int:
        """Waits until there is another value than now, and gives that."""

        self._range(address, 4)
        self._width(address, width)
        timeout_ms = self._positive(timeout_ms, "timeout_ms")
        response = self._request(
            Command.WAIT_MEMORY_CHANGED, pack(">IB3xI", address, width, timeout_ms), timeout_ms=timeout_ms
        )
        expect_size(response, 4, "memory wait")
        return int(unpack(">I", response)[0])

    def wait_memory_equals(
        self, address: int, expected: int, *, width: int = 4, mask: int | None = None, timeout_ms: int = 1_000
    ) -> int:
        """Waits until ``value & mask == expected & mask``, and gives the value."""

        self._range(address, 4)
        self._width(address, width)
        timeout_ms = self._positive(timeout_ms, "timeout_ms")
        most = (1 << (8 * width)) - 1
        mask = most if mask is None else mask
        if not 0 <= expected <= most or not 0 <= mask <= most:
            raise ValueError("expected and mask must fit width")
        response = self._request(
            Command.WAIT_MEMORY_EQUALS,
            pack(">IB3xIII", address, width, expected, mask, timeout_ms),
            timeout_ms=timeout_ms,
        )
        expect_size(response, 4, "memory wait")
        return int(unpack(">I", response)[0])

    # ── Hardware ─────────────────────────────────────────────────────────────

    def read_framebuffer(self) -> Framebuffer:
        """The next picture that is finished; in lockstep the last one."""

        return decode_framebuffer(self._request(Command.READ_FRAMEBUFFER))

    def read_gpu_state(self) -> GPUState:
        return decode_gpu_state(self._request(Command.READ_GPU_STATE))

    def read_vram(self, x: int = 0, y: int = 0, width: int = 1024, height: int = 512) -> VRAM:
        if min(x, y, width, height) < 0 or x + width > 1024 or y + height > 512:
            raise ValueError("VRAM is 1024 by 512 pixels")
        response = self._request(Command.READ_VRAM, pack(">4H", x, y, width, height))
        expect_size(response, 2 * width * height, "VRAM")
        return VRAM(width, height, response)

    def read_gte(self, *, timeout_ms: int = 1_000) -> GTEState:
        """The GTE's registers, from the next moment at which the game calls ``pace()``."""

        timeout_ms = self._positive(timeout_ms, "timeout_ms")
        return decode_gte(self._request(Command.READ_GTE, pack(">I", timeout_ms), timeout_ms=timeout_ms))

    def read_spu_state(self) -> SPUState:
        return decode_spu_state(self._request(Command.READ_SPU_STATE))

    def read_sound_ram(self, address: int = 0, length: int = 0x80000) -> bytes:
        if address < 0 or length < 0 or address + length > 0x80000:
            raise ValueError("sound RAM has 512 KiB")
        response = self._request(Command.READ_SOUND_RAM, pack(">II", address, length))
        expect_size(response, length, "sound RAM")
        return response

    # ── Time ─────────────────────────────────────────────────────────────────

    def wait_vsync(self, count: int = 1, *, timeout_ms: int | None = None) -> None:
        """Waits for ``count`` VBlanks."""

        count = self._positive(count, "count")
        timeout_ms = self._frames_timeout(count, timeout_ms)
        self._request(Command.WAIT_VSYNC_COUNT, pack(">II", count, timeout_ms), timeout_ms=timeout_ms)

    def wait_hsync_count(self, count: int = 1, *, timeout_ms: int = 1_000) -> None:
        """Waits for ``count`` HBlanks. The answer can come some milliseconds late."""

        count = self._positive(count, "count")
        timeout_ms = self._positive(timeout_ms, "timeout_ms")
        self._request(Command.WAIT_HSYNC_COUNT, pack(">II", count, timeout_ms), timeout_ms=timeout_ms)

    def wait_hsync_reach_line(self, line: int, *, timeout_ms: int = 1_000) -> None:
        """Waits for the HBlank before the given line of the next picture that has it."""

        if not 0 <= line <= 0xFFFF:
            raise ValueError("line must fit 16 bits")
        timeout_ms = self._positive(timeout_ms, "timeout_ms")
        self._request(Command.WAIT_HSYNC_REACH_LINE, pack(">H2xI", line, timeout_ms), timeout_ms=timeout_ms)
