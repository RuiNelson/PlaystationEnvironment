"""Wire constants and payload decoders. Not part of the public API."""

from __future__ import annotations

from enum import IntEnum
from struct import Struct, calcsize, unpack, unpack_from

from .exceptions import ProtocolError
from .models import Framebuffer, GPUState, GTEState, SPUState, Voice, VoicePhase

SOH = 0x01
ETX = 0x03
ACK = 0x06
NAK = 0x15
VERSION = 0x01
MAX_PAYLOAD = 16 * 1024 * 1024
HEADER = Struct(">BBBBII")

VOICES = 24
SPU_REGISTERS = 0x140


class Command(IntEnum):
    PING = 0x00
    RESTART_GAME = 0x01
    GET_GAME_UPTIME = 0x02
    GET_EXECUTION_DATA = 0x03
    SET_EXECUTION_DATA = 0x04
    GET_GAME_UPTIME_FRAMES = 0x05
    TRIGGER_OPTION_HOTKEY = 0x06
    GET_FLAGS = 0x07
    GET_GAME_DATA = 0x08
    PRESS_BUTTONS = 0x10
    RELEASE_BUTTONS = 0x11
    SET_LOCKSTEP = 0x12
    STEP_INPUT = 0x13
    HOLD_BUTTONS = 0x14
    QUEUE_PRESS_BUTTONS = 0x15
    PRESS_ANALOG = 0x16
    READ_MEMORY = 0x20
    WRITE_MEMORY = 0x21
    WAIT_MEMORY_CHANGED = 0x22
    WAIT_MEMORY_EQUALS = 0x23
    READ_FRAMEBUFFER = 0x30
    READ_GPU_STATE = 0x31
    READ_VRAM = 0x32
    READ_GTE = 0x33
    READ_SPU_STATE = 0x34
    READ_SOUND_RAM = 0x35
    WAIT_VSYNC_COUNT = 0x40
    WAIT_HSYNC_COUNT = 0x41
    WAIT_HSYNC_REACH_LINE = 0x42


def expect_size(payload: bytes, expected: int, label: str) -> None:
    if len(payload) != expected:
        raise ProtocolError(f"{label} response has {len(payload)} bytes; expected {expected}")


def decode_framebuffer(payload: bytes) -> Framebuffer:
    if len(payload) < 8:
        raise ProtocolError("framebuffer response is shorter than its header")
    width, height, pitch, pixel_format, reserved = unpack_from(">HHHBB", payload)
    if pixel_format != 1 or reserved != 0 or pitch < width * 3:
        raise ProtocolError("unsupported framebuffer format")
    expect_size(payload, 8 + height * pitch, "framebuffer")
    return Framebuffer(width, height, pitch, payload[8:])


def decode_gpu_state(payload: bytes) -> GPUState:
    layout = ">I6HBx4H2h6I4I"
    expect_size(payload, calcsize(layout), "GPU state")
    status, x, y, width, height, line, lines, flags, *rest = unpack(layout, payload)
    left, top, right, bottom, offset_x, offset_y = rest[:6]
    return GPUState(
        status=status,
        display_x=x,
        display_y=y,
        display_width=width,
        display_height=height,
        line=line,
        lines_per_frame=lines,
        display_enabled=bool(flags & 1),
        true_color=bool(flags & 2),
        interlaced=bool(flags & 4),
        odd_field=bool(flags & 8),
        pal=bool(flags & 16),
        in_vblank=bool(flags & 32),
        draw_left=left,
        draw_top=top,
        draw_right=right,
        draw_bottom=bottom,
        draw_offset_x=offset_x,
        draw_offset_y=offset_y,
        drawing=tuple(rest[6:12]),
        display=tuple(rest[12:16]),
    )


def decode_gte(payload: bytes) -> GTEState:
    expect_size(payload, 64 * 4, "GTE")
    registers = unpack(">64I", payload)
    return GTEState(tuple(registers[:32]), tuple(registers[32:]))


def _signed(value: int) -> int:
    return value - 0x10000 if value & 0x8000 else value


def decode_spu_state(payload: bytes) -> SPUState:
    expect_size(payload, 2 * SPU_REGISTERS + 8 * VOICES, "SPU state")
    registers = tuple(unpack_from(f">{SPU_REGISTERS}H", payload))
    voices: list[Voice] = []
    for index in range(VOICES):
        address, phase = unpack_from(">IB", payload, 2 * SPU_REGISTERS + 8 * index)
        left, right, pitch, start, adsr_low, adsr_high, level, repeat = registers[8 * index : 8 * index + 8]
        now = 0x200 // 2 + 2 * index
        try:
            voice_phase = VoicePhase(phase)
        except ValueError as error:
            raise ProtocolError(f"unknown envelope phase {phase}") from error
        voices.append(
            Voice(
                volume_left=left,
                volume_right=right,
                pitch=pitch,
                start=start * 8,
                repeat=repeat * 8,
                envelope=adsr_high << 16 | adsr_low,
                level=level,
                current_left=_signed(registers[now]),
                current_right=_signed(registers[now + 1]),
                address=address,
                phase=voice_phase,
            )
        )
    return SPUState(registers, tuple(voices))
