"""Typed values that go to and come from the server."""

from __future__ import annotations

from dataclasses import dataclass
from enum import IntEnum, IntFlag
from pathlib import Path
from struct import unpack_from


class Buttons(IntFlag):
    """A pad's buttons, to be combined with ``|``."""

    NONE = 0
    SELECT = 1 << 0
    L3 = 1 << 1
    R3 = 1 << 2
    START = 1 << 3
    UP = 1 << 4
    RIGHT = 1 << 5
    DOWN = 1 << 6
    LEFT = 1 << 7
    L2 = 1 << 8
    R2 = 1 << 9
    L1 = 1 << 10
    R1 = 1 << 11
    TRIANGLE = 1 << 12
    CIRCLE = 1 << 13
    CROSS = 1 << 14
    SQUARE = 1 << 15


@dataclass(frozen=True)
class Pad:
    """What is held on a pad: buttons, and the sticks as ``(x, y)`` from 0 (left or up)
    through 128 (the middle) to 255. The sticks only count on a DualShock in analog mode;
    see :meth:`PlaystationClient.press_analog`."""

    buttons: Buttons | int = Buttons.NONE
    left: tuple[int, int] = (128, 128)
    right: tuple[int, int] = (128, 128)

    def __post_init__(self) -> None:
        if not 0 <= int(self.buttons) <= 0xFFFF:
            raise ValueError("buttons must fit 16 bits")
        if not all(0 <= axis <= 255 for axis in (*self.left, *self.right)):
            raise ValueError("stick positions must be in 0..255")


@dataclass(frozen=True)
class StepResult:
    """The frame that lockstep stopped at, and the memory asked for."""

    frame: int
    memory: bytes


@dataclass(frozen=True)
class Framebuffer:
    """A finished picture, three bytes a pixel: red, green, blue."""

    width: int
    height: int
    pitch: int
    rgb: bytes

    def __post_init__(self) -> None:
        if self.pitch < self.width * 3 or len(self.rgb) != self.height * self.pitch:
            raise ValueError("the size of the picture does not match its dimensions")

    def pixel(self, x: int, y: int) -> tuple[int, int, int]:
        if not (0 <= x < self.width and 0 <= y < self.height):
            raise IndexError("pixel is outside the picture")
        offset = y * self.pitch + x * 3
        red, green, blue = self.rgb[offset : offset + 3]
        return red, green, blue

    def save_ppm(self, path: str | Path) -> None:
        """Saves it as a binary PPM image."""

        with Path(path).open("wb") as stream:
            stream.write(f"P6\n{self.width} {self.height}\n255\n".encode("ascii"))
            for y in range(self.height):
                stream.write(self.rgb[y * self.pitch : y * self.pitch + self.width * 3])


@dataclass(frozen=True)
class GPUState:
    """The GPU's settings and where the television's beam is."""

    status: int  #: GPUSTAT
    display_x: int  #: where in VRAM the picture comes from
    display_y: int
    display_width: int  #: in dots
    display_height: int
    line: int
    lines_per_frame: int
    display_enabled: bool
    true_color: bool  #: 24 bits a dot
    interlaced: bool
    odd_field: bool
    pal: bool
    in_vblank: bool
    draw_left: int  #: the drawing area, inclusive
    draw_top: int
    draw_right: int
    draw_bottom: int
    draw_offset_x: int
    draw_offset_y: int
    drawing: tuple[int, ...]  #: the parameters of GP0(E1h) to GP0(E6h)
    display: tuple[int, ...]  #: the parameters of GP1(05h) to GP1(08h)


@dataclass(frozen=True)
class VRAM:
    """A block of VRAM: 16 bits a pixel, five each for red, green and blue from the
    lowest, then the mask bit."""

    width: int
    height: int
    data: bytes

    def pixel(self, x: int, y: int) -> int:
        if not (0 <= x < self.width and 0 <= y < self.height):
            raise IndexError("pixel is outside the block")
        return int(unpack_from("<H", self.data, 2 * (y * self.width + x))[0])

    def color(self, x: int, y: int) -> tuple[int, int, int]:
        """Red, green and blue, 0 to 31 each."""

        value = self.pixel(x, y)
        return value & 31, value >> 5 & 31, value >> 10 & 31


@dataclass(frozen=True)
class GTEState:
    """The registers of coprocessor 2, as ``mfc2`` and ``cfc2`` read them."""

    data: tuple[int, ...]
    control: tuple[int, ...]


class VoicePhase(IntEnum):
    ATTACK = 0
    DECAY = 1
    SUSTAIN = 2
    RELEASE = 3


@dataclass(frozen=True)
class Voice:
    """One of the SPU's 24 voices."""

    volume_left: int  #: the register, which may stand for a sweep
    volume_right: int
    pitch: int  #: 1000h is 44100 Hz
    start: int  #: addresses are in bytes of sound RAM
    repeat: int
    envelope: int  #: the ADSR registers as one number
    level: int  #: of the envelope now
    current_left: int  #: signed, the volume now
    current_right: int
    address: int  #: where it reads next
    phase: VoicePhase


@dataclass(frozen=True)
class SPUState:
    """The sound processor's registers from 1F801C00h on, and its voices."""

    registers: tuple[int, ...]
    voices: tuple[Voice, ...]

    def register(self, address: int) -> int:
        """The register at ``address``, for example 0x1F801DAA."""

        index, odd = divmod((address & 0x1FFFFFFF) - 0x1F801C00, 2)
        if odd or not 0 <= index < len(self.registers):
            raise ValueError("no SPU register has that address")
        return self.registers[index]
