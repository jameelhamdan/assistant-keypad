from keypad import hook


def test_slim_drops_tool_output_and_keeps_ask_input():
    p = {"session_id": "s", "tool_name": "Bash", "tool_input": {"command": "ls", "secret_blob": "x"},
         "tool_response": {"stdout": "file contents"}, "prompt": "p" * 3000}
    out = hook.slim(p)
    assert "tool_response" not in out and out["tool_input"] == {"command": "ls"} and len(out["prompt"]) == 301
    q = {"questions": [{"question": "Q?", "options": [{"label": "A"}]}]}
    assert hook.slim({"tool_name": "AskUserQuestion", "tool_input": q})["tool_input"] == {"questions": [{"question": "Q?"}]}


def test_slim_passes_the_transcript_path_not_its_text():
    out = hook.slim({"session_id": "s", "transcript_path": "/home/u/.claude/projects/p/s.jsonl"})
    assert out["transcript_path"].endswith("s.jsonl") and "transcript_texts" not in out


def test_hook_without_agent_prints_empty_object(tmp_path, monkeypatch, capsys):
    monkeypatch.setenv("KEYPAD_HOME", str(tmp_path))
    import io
    import sys
    monkeypatch.setattr(sys, "stdin", io.TextIOWrapper(io.BytesIO(b'{"session_id":"s"}')))
    assert hook.run_hook(["Stop"]) == 0
    assert capsys.readouterr().out == "{}"


def test_session_start_sends_where_the_terminal_is(monkeypatch):
    monkeypatch.setenv("TERM_PROGRAM", "iTerm.app")
    loc = hook.locator()
    assert loc["env"]["TERM_PROGRAM"] == "iTerm.app"
    assert loc["chain"] and all(isinstance(p, int) and isinstance(n, str) for p, n in loc["chain"])
