"""Python access to the remote protocol of PlaystationEnvironment."""

from .client import PlaystationClient
from .exceptions import (
    ConnectionClosedError,
    ErrorCode,
    PlaystationRemoteError,
    ProtocolError,
    RemoteTimeoutError,
    ServerError,
)
from .models import (
    VRAM,
    Buttons,
    Framebuffer,
    GPUState,
    GTEState,
    Pad,
    SPUState,
    StepResult,
    Voice,
    VoicePhase,
)

__all__ = [
    "Buttons",
    "ConnectionClosedError",
    "ErrorCode",
    "Framebuffer",
    "GPUState",
    "GTEState",
    "Pad",
    "PlaystationClient",
    "PlaystationRemoteError",
    "ProtocolError",
    "RemoteTimeoutError",
    "SPUState",
    "ServerError",
    "StepResult",
    "VRAM",
    "Voice",
    "VoicePhase",
]

__version__ = "0.1.0"
