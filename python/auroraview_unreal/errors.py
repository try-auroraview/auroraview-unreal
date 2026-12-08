"""Exceptions shared by the external client API."""

class AuroraViewError(Exception):
    """Base exception for client and remote failures."""


class ProtocolError(AuroraViewError):
    """The peer violated the negotiated wire contract."""


class ConnectionClosedError(AuroraViewError):
    """The connection closed before an operation completed."""


class RemoteError(AuroraViewError):
    def __init__(self, name, message, code=None, data=None):
        super().__init__(message)
        self.name, self.message, self.code, self.data = name, message, code, data


