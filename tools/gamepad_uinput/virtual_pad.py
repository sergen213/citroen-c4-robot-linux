"""uinput virtual Xbox 360 pad (045e:028e, xpad layout) with force-feedback rumble.

The kernel creates a real evdev joystick, so SDL3 opens it through the same
path as a USB pad. Rumble uploads/plays from the game are serviced here and
appended to `ff_log` (one JSON object per line) as evidence.
"""
from __future__ import annotations

import json
import os
import select
import threading
import time

from evdev import AbsInfo, UInput, ecodes as e

BUTTONS = {
    "A": e.BTN_SOUTH, "B": e.BTN_EAST, "X": e.BTN_NORTH, "Y": e.BTN_WEST,
    "LB": e.BTN_TL, "RB": e.BTN_TR, "BACK": e.BTN_SELECT, "START": e.BTN_START,
    "GUIDE": e.BTN_MODE, "LS": e.BTN_THUMBL, "RS": e.BTN_THUMBR,
}
# xpad reports the X button as BTN_X (== BTN_NORTH) and Y as BTN_Y (== BTN_WEST);
# SDL's 045e:028e mapping turns them back into face West/North.
AXES = {"LX": e.ABS_X, "LY": e.ABS_Y, "RX": e.ABS_RX, "RY": e.ABS_RY, "LT": e.ABS_Z, "RT": e.ABS_RZ}
DPAD = {"UP": (e.ABS_HAT0Y, -1), "DOWN": (e.ABS_HAT0Y, 1), "LEFT": (e.ABS_HAT0X, -1), "RIGHT": (e.ABS_HAT0X, 1)}


def uinput_unavailable_reason() -> str | None:
    """None when a virtual pad can be created, else a precise reason."""
    if not os.path.exists("/dev/uinput"):
        return "/dev/uinput does not exist (uinput module not loaded)"
    if not os.access("/dev/uinput", os.R_OK | os.W_OK):
        return "/dev/uinput is not readable+writable by this user (needs ACL or input group rule)"
    return None


class VirtualX360Pad:
    def __init__(self, ff_log: str | None = None, name: str = "Microsoft X-Box 360 pad"):
        stick = AbsInfo(value=0, min=-32768, max=32767, fuzz=16, flat=128, resolution=0)
        trigger = AbsInfo(value=0, min=0, max=255, fuzz=0, flat=0, resolution=0)
        hat = AbsInfo(value=0, min=-1, max=1, fuzz=0, flat=0, resolution=0)
        caps = {
            e.EV_KEY: sorted(BUTTONS.values()),
            e.EV_ABS: [(e.ABS_X, stick), (e.ABS_Y, stick), (e.ABS_Z, trigger), (e.ABS_RX, stick),
                       (e.ABS_RY, stick), (e.ABS_RZ, trigger), (e.ABS_HAT0X, hat), (e.ABS_HAT0Y, hat)],
            e.EV_FF: [e.FF_RUMBLE, e.FF_PERIODIC, e.FF_SQUARE, e.FF_TRIANGLE, e.FF_SINE, e.FF_GAIN],
        }
        self.ui = UInput(caps, name=name, vendor=0x045E, product=0x028E, version=0x110,
                         bustype=e.BUS_USB, max_effects=16)
        self.ff_log_path = ff_log
        self.ff_events: list[dict] = []
        self._effects: dict[int, dict] = {}
        self._lock = threading.Lock()
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._service_ff, daemon=True)
        self._thread.start()

    @property
    def device_path(self) -> str:
        return self.ui.device.path

    # --- input -----------------------------------------------------------
    def _sync(self) -> None:
        with self._lock:
            self.ui.syn()

    def button(self, name: str, down: bool) -> None:
        with self._lock:
            self.ui.write(e.EV_KEY, BUTTONS[name], 1 if down else 0)
            self.ui.syn()

    def axis(self, name: str, value: int) -> None:
        with self._lock:
            self.ui.write(e.EV_ABS, AXES[name], int(value))
            self.ui.syn()

    def dpad(self, direction: str | None) -> None:
        with self._lock:
            self.ui.write(e.EV_ABS, e.ABS_HAT0X, 0)
            self.ui.write(e.EV_ABS, e.ABS_HAT0Y, 0)
            if direction:
                code, value = DPAD[direction]
                self.ui.write(e.EV_ABS, code, value)
            self.ui.syn()

    def tap(self, name: str, hold: float = 0.25, gap: float = 0.25) -> None:
        """Press and release a button or d-pad direction; hold spans several 32 Hz ticks."""
        if name in DPAD:
            self.dpad(name); time.sleep(hold); self.dpad(None)
        else:
            self.button(name, True); time.sleep(hold); self.button(name, False)
        time.sleep(gap)

    def neutral(self) -> None:
        with self._lock:
            for code in BUTTONS.values():
                self.ui.write(e.EV_KEY, code, 0)
            for code in AXES.values():
                self.ui.write(e.EV_ABS, code, 0)
            self.ui.write(e.EV_ABS, e.ABS_HAT0X, 0)
            self.ui.write(e.EV_ABS, e.ABS_HAT0Y, 0)
            self.ui.syn()

    # --- force feedback ----------------------------------------------------
    def _record(self, entry: dict) -> None:
        entry["t"] = time.monotonic()
        self.ff_events.append(entry)
        if self.ff_log_path:
            with open(self.ff_log_path, "a", encoding="utf-8") as out:
                out.write(json.dumps(entry) + "\n")

    def _service_ff(self) -> None:
        fd = self.ui.fd
        while not self._stop.is_set():
            ready, _, _ = select.select([fd], [], [], 0.1)
            if not ready:
                continue
            try:
                events = list(self.ui.read())
            except (BlockingIOError, OSError):
                continue
            for event in events:
                if event.type == e.EV_UINPUT and event.code == e.UI_FF_UPLOAD:
                    upload = self.ui.begin_upload(event.value)
                    effect = upload.effect
                    entry = {"kind": "upload", "id": effect.id, "type": effect.type,
                             "length_ms": effect.ff_replay.length}
                    if effect.type == e.FF_RUMBLE:
                        entry["strong"] = effect.u.ff_rumble_effect.strong_magnitude
                        entry["weak"] = effect.u.ff_rumble_effect.weak_magnitude
                    upload.retval = 0
                    self.ui.end_upload(upload)
                    self._effects[effect.id] = entry
                    self._record(entry)
                elif event.type == e.EV_UINPUT and event.code == e.UI_FF_ERASE:
                    erase = self.ui.begin_erase(event.value)
                    erase.retval = 0
                    self.ui.end_erase(erase)
                    self._record({"kind": "erase", "id": erase.effect_id})
                elif event.type == e.EV_FF and event.code != e.FF_GAIN:
                    base = dict(self._effects.get(event.code, {"id": event.code}))
                    base["kind"] = "play" if event.value else "stop"
                    self._record(base)

    def close(self) -> None:
        self._stop.set()
        self._thread.join(timeout=1)
        try:
            self.neutral()
        finally:
            self.ui.close()
