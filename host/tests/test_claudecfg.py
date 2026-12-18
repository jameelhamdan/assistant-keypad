import json

from keypad import claudecfg


def test_install_uninstall_preserves_other_settings(tmp_path, monkeypatch):
    monkeypatch.setenv("CLAUDE_CONFIG_DIR", str(tmp_path))
    orig = {"model": "opus", "env": {"FOO": "1"},
            "hooks": {"Stop": [{"hooks": [{"type": "command", "command": "/usr/bin/other"}]}]}}
    (tmp_path / "settings.json").write_text(json.dumps(orig))
    binary = "/Applications/Keypad.app/Contents/MacOS/keypad"
    claudecfg.install(binary)
    claudecfg.install(binary)  # idempotent
    st = claudecfg.check(binary)
    assert st.installed and st.hooks == len(claudecfg.EVENTS)
    assert claudecfg.check("/other/keypad").stale
    m = json.loads((tmp_path / "settings.json").read_text())
    assert len(m["hooks"]["Stop"]) == 2, "foreign Stop hook lost or duplicated"
    assert m["env"] == {"FOO": "1"}

    claudecfg.uninstall()
    m = json.loads((tmp_path / "settings.json").read_text())
    assert m == orig


def test_unchanged_install_writes_no_backup(tmp_path, monkeypatch):
    monkeypatch.setenv("CLAUDE_CONFIG_DIR", str(tmp_path))
    (tmp_path / "settings.json").write_text("{}")
    for _ in range(3):
        claudecfg.install("/x/keypad")
    assert len(list(tmp_path.glob("settings.json.keypad-backup-*"))) == 1


def test_the_turn_hooks_are_installed_and_pretooluse_is_matched(tmp_path, monkeypatch):
    monkeypatch.setenv("CLAUDE_CONFIG_DIR", str(tmp_path))
    claudecfg.install("/x/keypad")
    hooks = json.loads((tmp_path / "settings.json").read_text())["hooks"]
    assert sorted(hooks) == ["Notification", "PermissionRequest", "PreToolUse", "SessionEnd", "SessionStart", "Stop",
                             "StopFailure", "UserPromptSubmit"]
    assert hooks["PreToolUse"][0]["matcher"] == "AskUserQuestion"  # not run on every tool call
    assert "matcher" not in hooks["Stop"][0]


def test_only_the_permission_hook_waits(tmp_path, monkeypatch):
    monkeypatch.setenv("CLAUDE_CONFIG_DIR", str(tmp_path))
    claudecfg.install("/x/keypad")
    hooks = json.loads((tmp_path / "settings.json").read_text())["hooks"]
    waits = {ev: g["hooks"][0]["timeout"] for ev, gs in hooks.items() for g in gs}
    assert waits.pop("PermissionRequest") == claudecfg.DECIDE_TIMEOUT
    assert set(waits.values()) == {claudecfg.QUICK_TIMEOUT}


def test_an_older_install_with_short_timeouts_is_flagged(tmp_path, monkeypatch):
    monkeypatch.setenv("CLAUDE_CONFIG_DIR", str(tmp_path))
    claudecfg.install("/x/keypad")
    p = tmp_path / "settings.json"
    m = json.loads(p.read_text())
    m["hooks"]["PermissionRequest"][0]["hooks"][0]["timeout"] = claudecfg.QUICK_TIMEOUT
    p.write_text(json.dumps(m))
    st = claudecfg.check("/x/keypad")
    assert st.old and not st.installed
    claudecfg.install("/x/keypad")
    assert claudecfg.check("/x/keypad").installed


def test_an_older_install_is_reported_and_replaced(tmp_path, monkeypatch):
    monkeypatch.setenv("CLAUDE_CONFIG_DIR", str(tmp_path))
    old = {"type": "command", "command": "/x/keypad", "args": ["hook", "Stop"], "timeout": 3630}
    (tmp_path / "settings.json").write_text(json.dumps({"hooks": {"Stop": [{"hooks": [old]}]},
                                                        "env": {"CLAUDE_CODE_STOP_HOOK_BLOCK_CAP": "20"}}))
    assert not claudecfg.check("/x/keypad").installed
    claudecfg.install("/x/keypad")
    m = json.loads((tmp_path / "settings.json").read_text())
    assert claudecfg.check("/x/keypad").installed and "env" not in m and len(m["hooks"]["Stop"]) == 1
