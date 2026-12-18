import logging
import threading
import time

import fakekeypad
import pytest

from keypad import config
from keypad.core.agent import Agent
from keypad.core.ctx import Ctx
from keypad.device.hub import Hub

SID = "sess-0001-aaaa"


class Env:
    def __init__(self, policy, connect: bool):
        store, err = config.Store.open()
        assert err is None
        log = logging.getLogger("test")
        self.a = Agent(config.Config(), store, log)
        self.hub = Hub(store, self.a, log=log)
        self.a.hub = self.hub
        self.stop = threading.Event()
        threading.Thread(target=self.a.run, args=(self.stop,), daemon=True).start()
        self.fake = None
        if connect:
            self.fake = fakekeypad.Fake("kp-000001", policy)
            threading.Thread(target=self.hub.serve, args=(self.fake,), daemon=True).start()
            deadline = time.time() + 2
            while not self.hub.conns():
                assert time.time() < deadline, "fake keypad never connected"
                time.sleep(0.005)

    def hook(self, event, p):
        p.setdefault("session_id", SID)
        p.setdefault("cwd", "/work/money-mind")
        return self.a.hook(Ctx(), event, p)

    def hook_bg(self, event, p):
        """A hook that may wait (a permission request with a keypad connected): runs in a thread.
        Returns a function that waits for its answer."""
        out = []
        t = threading.Thread(target=lambda: out.append(self.hook(event, p)), daemon=True)
        t.start()

        def result(timeout=5.0):
            t.join(timeout)
            assert out, f"{event}: the hook never returned"
            return out[0]
        return result

    def close(self):
        self.stop.set()
        if self.fake:
            self.fake.close()


@pytest.fixture
def home(tmp_path, monkeypatch):
    monkeypatch.setenv("KEYPAD_HOME", str(tmp_path))
    monkeypatch.setenv("CLAUDE_CONFIG_DIR", str(tmp_path / "claude"))  # no real sessions to discover
    return tmp_path


@pytest.fixture
def env(home):
    made = []

    def make(policy=fakekeypad.first_key, connect=True):
        e = Env(policy, connect)
        made.append(e)
        return e

    yield make
    for e in made:
        e.close()


def behavior(out):
    return out.get("hookSpecificOutput", {}).get("decision", {}).get("behavior", "")
