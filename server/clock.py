"""The server's clock: the real time, or one fixed time so recorded sessions replay the same.

Every time a reply carries (ping's STIM, login's TNOW, the login times, a new player's
"created") comes from now(), in nhl_server.py and hut.py alike.
"""

from __future__ import annotations

import time

_fixed: int | None = None


def set_fixed(seconds: int | None) -> None:
    """Make now() return this many seconds since 1970 from here on (None: the real time)."""
    global _fixed
    _fixed = seconds


def now() -> int:
    return _fixed if _fixed is not None else int(time.time())
