"""JSON decoding limits shared by external client transport readers."""

import json

from .errors import ProtocolError

MAX_JSON_DEPTH = 64


def decode_frame(text):
    def reject_constant(value):
        raise ProtocolError("Non-JSON number in parent IPC frame: " + value)

    value = json.loads(text, parse_constant=reject_constant)
    pending = [(value, 1)]
    while pending:
        item, depth = pending.pop()
        if not isinstance(item, (dict, list)):
            continue
        if depth > MAX_JSON_DEPTH:
            raise ProtocolError("Parent IPC JSON exceeds the nesting limit")
        children = item.values() if isinstance(item, dict) else item
        pending.extend((child, depth + 1) for child in children
                       if isinstance(child, (dict, list)))
    return value
