import json

from keypad import config


def test_round_trip(home):
    c = config.Config()
    c.behavior.notify_when_finished = False
    config.save(c)
    raw = json.loads(config.config_path().read_text())
    assert raw["behavior"] == {"notify_when_finished": False, "auto_update": True}
    back, err = config.load()
    assert err is None and back == c


def test_unknown_and_older_keys_are_ignored(home):
    config.config_path().parent.mkdir(parents=True, exist_ok=True)
    config.config_path().write_text('{"keys": {"allow": 2}, "behavior": {"timeout": 120, "ask_when_finished": 60, '
                                    '"auto_update": false}}')
    c, err = config.load()
    assert err is None and c.behavior.auto_update is False and set(c.to_dict()) == {"behavior"}
    assert "timeout" not in c.to_dict()["behavior"]


def test_damaged_state_moved_aside(home):
    config.state_path().parent.mkdir(parents=True, exist_ok=True)
    config.state_path().write_text("{broken")
    s, err = config.Store.open()
    assert s is not None and err is not None and "damaged" in str(err)
    assert len(list(home.glob("state.json.damaged-*"))) == 1
    assert s.host_id().startswith("h-")


def test_store_view_hides_key(home):
    s, _ = config.Store.open()
    d = s.update("kp-1", lambda d: setattr(d, "key", "secret"))
    assert d.view()["key"] == "" and d.view()["paired"] is True


def test_string_booleans_in_hand_edited_files():
    c = config.Config.from_dict({"behavior": {"notify_when_finished": "no", "auto_update": "yes"}})
    assert c.behavior.notify_when_finished is False and c.behavior.auto_update is True
