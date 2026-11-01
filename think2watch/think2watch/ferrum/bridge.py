"""Transports that deliver FerrumCommands to a watch (or to a log).

    make_bridge("mock")                       in-memory, for tests and the demo
    make_bridge("stdout")                     JSON lines on stdout
    make_bridge("serial:/dev/ttyUSB0:115200") JSON line per command to a watch MCU over serial
    make_bridge("http://host:8080/cmd")       POST JSON to a gateway (e.g. a Ferrum endpoint)

A Ferrum integration is one more subclass with the same send()/ack contract.
"""
from __future__ import annotations

import json
import sys
import time
import urllib.error
import urllib.request
from abc import ABC, abstractmethod

from .schema import FerrumAck, FerrumCommand


class FerrumBridge(ABC):
    name = "abstract"

    @abstractmethod
    def send(self, cmd: FerrumCommand) -> FerrumAck: ...

    def haptic(self, pattern: str = "double") -> FerrumAck:
        return self.send(FerrumCommand("haptic.pulse", {"pattern": pattern}, via="engine"))

    def show(self, text: str, ms: int = 2000) -> FerrumAck:
        return self.send(FerrumCommand("display.show", {"text": text, "ms": ms}, via="engine"))

    def close(self) -> None:
        pass

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


class MockBridge(FerrumBridge):
    name = "mock"

    def __init__(self, fail_actions: tuple[str, ...] = ()):
        self.sent: list[FerrumCommand] = []
        self.fail_actions = set(fail_actions)

    def send(self, cmd: FerrumCommand) -> FerrumAck:
        self.sent.append(cmd)
        ok = cmd.action not in self.fail_actions
        return FerrumAck(ok, "mock" if ok else "mock failure")

    @property
    def actions(self) -> list[str]:
        return [c.action for c in self.sent]

    @property
    def commands(self) -> list[str]:
        return [c.command for c in self.sent if c.command]


class StdoutBridge(FerrumBridge):
    name = "stdout"

    def __init__(self, stream=None):
        self.stream = stream or sys.stdout

    def send(self, cmd: FerrumCommand) -> FerrumAck:
        self.stream.write(cmd.to_json() + "\n")
        self.stream.flush()
        return FerrumAck(True, "printed")


class JsonlSerialBridge(FerrumBridge):
    """One JSON object per line to a device; the device may answer a line starting with 'ok' or 'err'."""

    name = "serial"

    def __init__(self, port: str, baud: int = 115200, ack_timeout: float = 0.25):
        import serial

        self._ser = serial.Serial(port, baud, timeout=ack_timeout)
        time.sleep(0.2)

    def send(self, cmd: FerrumCommand) -> FerrumAck:
        t0 = time.monotonic()
        self._ser.write((cmd.to_json() + "\n").encode("utf-8"))
        self._ser.flush()
        line = self._ser.readline().decode("utf-8", "replace").strip()
        dt = (time.monotonic() - t0) * 1000
        if not line:
            return FerrumAck(True, "sent, no ack", dt)
        return FerrumAck(line.lower().startswith(("ok", "ack")), line, dt)

    def close(self) -> None:
        self._ser.close()


class HttpBridge(FerrumBridge):
    name = "http"

    def __init__(self, url: str, timeout: float = 2.0, headers: dict | None = None):
        self.url = url
        self.timeout = timeout
        self.headers = {"Content-Type": "application/json", **(headers or {})}

    def send(self, cmd: FerrumCommand) -> FerrumAck:
        t0 = time.monotonic()
        req = urllib.request.Request(self.url, data=cmd.to_json().encode("utf-8"), headers=self.headers, method="POST")
        try:
            with urllib.request.urlopen(req, timeout=self.timeout) as resp:
                body = resp.read(2000).decode("utf-8", "replace")
                return FerrumAck(200 <= resp.status < 300, body, (time.monotonic() - t0) * 1000)
        except urllib.error.HTTPError as e:
            return FerrumAck(False, f"http {e.code}", (time.monotonic() - t0) * 1000)
        except (urllib.error.URLError, TimeoutError, OSError) as e:
            return FerrumAck(False, f"unreachable: {e}", (time.monotonic() - t0) * 1000)


def make_bridge(spec: str) -> FerrumBridge:
    if spec == "mock":
        return MockBridge()
    if spec == "stdout":
        return StdoutBridge()
    if spec.startswith("serial:"):
        _, _, rest = spec.partition(":")
        port, _, baud = rest.partition(":")
        return JsonlSerialBridge(port, int(baud or 115200))
    if spec.startswith(("http://", "https://")):
        return HttpBridge(spec)
    raise ValueError(f"unknown bridge spec {spec!r}")
