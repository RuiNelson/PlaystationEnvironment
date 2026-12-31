"""Exceptions raised by :mod:`playstation_remote`."""

from __future__ import annotations

from enum import IntEnum


class ErrorCode(IntEnum):
    """Why the server refused a request."""

    MALFORMED_PAYLOAD = 1
    UNKNOWN_COMMAND = 2
    TIMEOUT = 3
    INVALID_ARGUMENT = 4
    UNAVAILABLE = 5
    TOO_LARGE = 6
    INTERNAL = 7


class PlaystationRemoteError(Exception):
    """Base class of all errors of client and server."""


class ConnectionClosedError(PlaystationRemoteError):
    """The server closed the connection before its answer was complete."""


class ProtocolError(PlaystationRemoteError):
    """The server's answer does not follow the protocol."""


class ServerError(PlaystationRemoteError):
    """The server refused a request."""

    def __init__(self, code: ErrorCode | int, message: str, *, command: int, request_id: int) -> None:
        try:
            self.code: ErrorCode | int = ErrorCode(code)
        except ValueError:
            self.code = code
        self.message = message
        self.command = command
        self.request_id = request_id
        label = self.code.name if isinstance(self.code, ErrorCode) else str(self.code)
        super().__init__(f"server error {label}: {message}" if message else f"server error {label}")


class RemoteTimeoutError(ServerError, TimeoutError):
    """What a request waited for did not come in time."""
