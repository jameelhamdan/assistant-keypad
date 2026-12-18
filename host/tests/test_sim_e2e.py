"""The whole product, no hardware: the real host (Agent, Hub, hooks, dialogs) talking to the real firmware
UI and key logic (firmware/sim). Claude Code's hook calls go in; the simulated keypad shows the sessions,
and its keys come back as "show" and "bring to front" requests.

    python firmware/sim/build.py   (once, and after firmware changes)
"""

import json
import logging
import queue
import sys
import threading
import time
from pathlib import Path

import pytest

SIM_DIR = Path(__file__).resolve().parents[2] / "firmware" / "sim"
sys.path.insert(0, str(SIM_DIR))
keypad_sim = pytest.importorskip("keypad_sim")
pytestmark = pytest.mark.skipif(not keypad_sim.EXE.exists(), reason="build the simulator: python firmware/sim/build.py")

from conftest import SID  # noqa: E402

from keypad import config  # noqa: E402
from keypad.core.agent import Agent  # noqa: E402
from keypad.core.ctx import Ctx  # noqa: E402
from keypad.device.hub import Hub  # noqa: E402
from keypad.device.links import Link, LinkClosed  # noqa: E402

SHOTS = SIM_DIR / "out" / "e2e"


class SimLink(Link):
    """The simulated keypad as a Wi-Fi link: host messages go in, what the keypad sends comes out."""

    kind = "wifi"
    addr = "sim"

    def __init__(self):
        self.sim = keypad_sim.Sim()
        self.sim.host(False)  # the real Hub pings; the simulator must not play the host as well
        self.sim.tx.clear()  # what the simulator's own stand-in host provoked while booting (a hello and a pong)
        self._lock = threading.Lock()
        self._rx: queue.Queue[bytes | None] = queue.Queue()
        self.sent: list[dict] = []  # host -> keypad, in order
        self._closed = False

    def _pump(self) -> None:
        while self.sim.tx:
            self._rx.put(json.dumps(self.sim.tx.pop(0)).encode())

    def send(self, msg: bytes) -> None:
        if self._closed:
            raise LinkClosed("closed")
        m = json.loads(msg)
        with self._lock:
            self.sent.append(m)
            self.sim.msg(m)
            self._pump()

    def recv(self) -> bytes:
        while True:
            try:
                b = self._rx.get(timeout=0.2)
            except queue.Empty:
                if self._closed:
                    raise LinkClosed("closed") from None
                continue
            if b is None:
                raise LinkClosed("closed")
            return b

    def close(self) -> None:
        self._closed = True
        self._rx.put(None)

    # ---- the person at the keypad ----

    def key(self, k: int) -> None:
        with self._lock:
            self.sim.key(k)
            self._pump()

    def pick(self, n: int) -> None:
        with self._lock:
            self.sim.pick(n)
            self._pump()

    def wait(self, ms: int) -> None:
        with self._lock:
            self.sim.wait(ms)
            self._pump()

    def screens(self) -> list[dict]:
        """Screens in order, each id once: a reconnect may legitimately send the current screen again."""
        seen: dict[str, dict] = {}
        for m in self.sent:
            if m["t"] == "screen":
                seen.setdefault(m["id"], m)
        return list(seen.values())

    def toasts(self) -> list[dict]:
        return [m for m in self.sent if m["t"] == "toast"]

    def image(self):
        with self._lock:
            return self.sim.image()

    def shot(self, name: str) -> None:
        with self._lock:
            self.sim.shot(SHOTS / f"{name}.png", scale=3)

    def close_sim(self) -> None:
        self.close()
        with self._lock:
            self.sim.close()


class Rig:
    def __init__(self):
        store, err = config.Store.open()
        assert err is None
        log = logging.getLogger("test")
        self.agent = Agent(config.Config(), store, log)
        self.hub = Hub(store, self.agent, log=log)
        self.agent.hub = self.hub
        self.stop = threading.Event()
        threading.Thread(target=self.agent.run, args=(self.stop,), daemon=True).start()
        self.kp = SimLink()
        threading.Thread(target=self.hub.serve, args=(self.kp,), daemon=True).start()
        deadline = time.time() + 5
        while not self.hub.conns():
            assert time.time() < deadline, "the simulated keypad never said hello"
            time.sleep(0.01)
        self.kp.wait(1500)  # past the boot screen
        self.results: dict[str, dict] = {}

    def hook_async(self, name: str, event: str, p: dict) -> None:
        p.setdefault("session_id", SID)
        p.setdefault("cwd", "/work/money-mind")
        threading.Thread(target=lambda: self.results.update({name: self.agent.hook(Ctx(), event, p)}), daemon=True).start()

    def wait_screen(self, n: int = 1) -> dict:
        end = time.time() + 5
        while len(self.kp.screens()) < n:
            assert time.time() < end, "no screen reached the keypad"
            time.sleep(0.01)
        self.kp.wait(400)  # the keypad ignores a press that began before its screen: so does a person
        return self.kp.screens()[n - 1]

    def result(self, name: str) -> dict:
        end = time.time() + 5
        while name not in self.results:
            assert time.time() < end, f"{name}: the hook never returned"
            time.sleep(0.01)
        return self.results[name]

    def close(self) -> None:
        self.stop.set()
        self.kp.close_sim()


@pytest.fixture
def rig(home):
    if not keypad_sim.EXE.exists():  # the pytestmark above covers this module only, not the ones that import this fixture
        pytest.skip("build the simulator: python firmware/sim/build.py")
    made = []

    def make(**kw):
        r = Rig(**kw)
        made.append(r)
        return r

    yield make
    for r in made:
        r.close()


PERMISSION = {"tool_name": "Bash", "tool_input": {"command": "pytest -q", "description": "Run the tests"}}



class FakeFocus:
    def __init__(self):
        self.asked = []

    def activate(self, loc, title=""):
        self.asked.append(loc)
        return True

    def front(self):
        return None

    def showing(self, loc, fr):
        return False

    def supported(self):
        return True


def settle(r, ms=600):
    time.sleep(0.4)
    r.kp.wait(ms)


def test_a_session_asking_comes_to_the_front_and_a_key_brings_its_tab_up(rig):
    r = rig()
    r.agent.focuser = FakeFocus()
    a = {"session_id": "aaaaaaaa-1", "cwd": "/w/one", "locator": {"chain": [[11, "wt.exe"]]}}
    b = {"session_id": "bbbbbbbb-2", "cwd": "/w/two", "locator": {"chain": [[22, "wt.exe"]]}}
    r.agent.hook(Ctx(), "SessionStart", dict(a))
    r.agent.hook(Ctx(), "SessionStart", dict(b))
    r.agent.hook(Ctx(), "UserPromptSubmit", {**a, "prompt": "go"})
    settle(r)
    r.hook_async("perm", "PermissionRequest", {**b, "tool_name": "Bash", "tool_input": {"command": "ls"}})
    settle(r)
    st = [m for m in r.kp.sent if m["t"] == "status"][-1]
    assert st["sel"] == "bbbbbbbb" and st["sessions"][[x["id"] for x in st["sessions"]].index("bbbbbbbb")]["state"] == "attention"
    r.kp.shot("attention")
    r.kp.key(0)  # the knob press: bring the shown session's tab to the front
    deadline = time.time() + 3
    while not r.agent.focuser.asked and time.time() < deadline:
        time.sleep(0.02)
    assert r.agent.focuser.asked == [{"chain": [[22, "wt.exe"]]}]
    r.kp.key(5)  # no
    assert r.result("perm")["hookSpecificOutput"]["decision"]["behavior"] == "deny"


def test_a_permission_request_is_allowed_with_key_7(rig):
    r = rig()
    r.hook_async("perm", "PermissionRequest", {"tool_name": "Bash", "tool_input": {"command": "npm test"}})
    settle(r, 1000)
    r.kp.shot("permission")
    r.kp.key(7)
    assert r.result("perm") == {"hookSpecificOutput": {"hookEventName": "PermissionRequest",
                                                       "decision": {"behavior": "allow"}}}


def test_a_number_key_shows_that_session_and_again_brings_it_up(rig):
    r = rig()
    r.agent.focuser = FakeFocus()
    for sid in ("aaaaaaaa-1", "bbbbbbbb-2"):
        r.agent.hook(Ctx(), "SessionStart", {"session_id": sid, "cwd": "/w/" + sid[:1], "locator": {"chain": [[1, sid]]}})
    settle(r)
    r.kp.key(2)
    settle(r)
    assert r.agent.sessions.current().id == "bbbbbbbb-2"
    r.kp.key(2)
    deadline = time.time() + 3
    while not r.agent.focuser.asked and time.time() < deadline:
        time.sleep(0.02)
    assert r.agent.focuser.asked == [{"chain": [[1, "bbbbbbbb-2"]]}]


def test_claude_finishing_lights_the_keypad(rig):
    r = rig()
    r.agent.hook(Ctx(), "UserPromptSubmit", {"session_id": SID, "cwd": "/w/app", "prompt": "go"})
    r.agent.hook(Ctx(), "Stop", {"session_id": SID, "cwd": "/w/app", "last_assistant_message": "Done."})
    settle(r)
    assert any("finished" in t["text"] for t in r.kp.toasts())
    r.kp.shot("finished")
