import logging

from keypad import config
from keypad.core.agent import Agent
from keypad.server import Server


def server(home):
    store, _ = config.Store.open()
    log = logging.getLogger("test")
    return Server(Agent(config.Config(), store, log), "/x/keypad", log, lambda: None)


def call(srv, method, path, body=None):
    return srv.handle(method, path, body, lambda: False)


def test_config_round_trip_over_the_api(home):
    srv = server(home)
    _, c = call(srv, "GET", "/config")
    c["behavior"]["notify_when_finished"] = False
    assert call(srv, "PUT", "/config", c)[0] == 200
    assert srv.a.config().behavior.notify_when_finished is False


def test_status_tells_whether_you_are_at_the_pc(home):
    srv = server(home)
    assert call(srv, "GET", "/status")[1]["presence"] == {"known": False}


def test_every_hook_answers_no_decision(home):
    srv = server(home)
    for ev in ("SessionStart", "UserPromptSubmit", "PermissionRequest", "Notification", "Stop", "StopFailure", "x"):
        assert call(srv, "POST", "/hook", {"event": ev, "payload": {"session_id": "s", "tool_name": "Bash"}}) == (200, {})


def test_focus_an_unknown_session_is_an_error(home):
    assert call(server(home), "POST", "/focus", {"id": "nope"})[0] == 400


def test_status_carries_health_counters(home):
    srv = server(home)
    srv.a.hook(__import__("keypad.core.ctx", fromlist=["Ctx"]).Ctx(), "SessionStart", {"session_id": "s", "cwd": "/x"})
    st = call(srv, "GET", "/status")[1]["stats"]
    assert st["hooks"]["SessionStart"]["n"] == 1 and "uptime" in st


def test_an_update_is_only_done_when_the_keypad_comes_back_with_the_new_firmware(home, monkeypatch):
    from keypad import firmware
    from keypad import server as servermod

    srv = server(home)
    monkeypatch.setattr(firmware, "version", lambda: "1.2.0")
    monkeypatch.setattr(servermod, "UPDATE_RECONNECT", 0.2)

    class C:
        hello = {"fw": "1.1.0"}

    srv.a.hub = type("H", (), {"wait_reconnect": lambda s, i, o, t: C()})()
    assert "rolled back" in srv.check_updated("kp-1", None)
    C.hello = {"fw": "1.2.0"}
    assert srv.check_updated("kp-1", None) is None
    srv.a.hub = type("H", (), {"wait_reconnect": lambda s, i, o, t: None})()
    assert "did not reconnect" in srv.check_updated("kp-1", None)


def test_always_full_brightness_is_a_keypad_setting(home):
    srv = server(home)
    srv.a.store.update("kp-1", lambda d: None)
    sent = []
    srv.a.hub = type("Hub", (), {"send_settings": staticmethod(sent.append)})()
    assert call(srv, "PATCH", "/devices/kp-1", {"full_bright": True})[0] == 200
    assert srv.a.store.device("kp-1").full_bright and sent == ["kp-1"]
