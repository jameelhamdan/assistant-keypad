from types import SimpleNamespace

from keypad.focus import procs


def fake(pid):
    return SimpleNamespace(pid=pid)


def test_a_session_gets_the_process_in_its_folder_or_a_parent(monkeypatch):
    monkeypatch.setattr(procs, "locator_of", lambda p: {"chain": [[p.pid, "claude"]]})
    ps = [(procs._norm("/w/app"), fake(1)), (procs._norm("/w/web"), fake(2)), (procs._norm("/w/app/sub"), fake(3))]
    got = procs.match([("a", "/w/app/sub/deep"), ("b", "/w/web"), ("c", "/w/none")], procs=ps)
    assert got == {"a": {"chain": [[3, "claude"]]}, "b": {"chain": [[2, "claude"]]}}


def test_known_and_ambiguous_processes_are_left_alone(monkeypatch):
    monkeypatch.setattr(procs, "locator_of", lambda p: {"chain": [[p.pid, "claude"]]})
    ps = [(procs._norm("/w/app"), fake(1)), (procs._norm("/w/app"), fake(2))]
    assert procs.match([("a", "/w/app")], procs=ps) == {}
    assert procs.match([("a", "/w/app")], known={1}, procs=ps) == {"a": {"chain": [[2, "claude"]]}}


def test_one_process_goes_to_the_newest_session_only(monkeypatch):
    monkeypatch.setattr(procs, "locator_of", lambda p: {"chain": [[p.pid, "claude"]]})
    got = procs.match([("new", "/w/app"), ("old", "/w/app")], procs=[(procs._norm("/w/app"), fake(1))])
    assert list(got) == ["new"]


def test_a_real_process_makes_a_locator():
    import psutil

    loc = procs.locator_of(psutil.Process())
    assert loc["chain"][0][0] == psutil.Process().pid and "env" in loc
