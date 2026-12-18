"""Example host messages (what the agent sends) for every screen, used by shots.py, the tests and the live viewer."""


def session(id, slot, state, project, name="", title="", detail="", since=72, ago=3, mode="default", **kw):
    return {"id": id, "slot": slot, "project": project, "name": name, "state": state, "title": title,
            "detail": detail, "since": since, "ago": ago, "mode": mode, **kw}


SESSIONS = [
    session("aaaa0001", 0, "tool", "money-mind", "Fix tests", "Running", "pytest -q api/", mode="acceptEdits"),
    session("bbbb0002", 1, "swarm", "web", "Redesign settings", "Thinking", "", sub=3, since=245),
    session("cccc0003", 2, "attention", "infra", "Rotate certs", "Permission", "Bash: kubectl apply -f certs.yaml", ago=40,
            ask="7"),
    session("dddd0004", 3, "done", "docs", "Write changelog", "Finished", "Added the 3.0 notes to CHANGELOG.md.", ago=95),
    session("eeee0005", 5, "background", "api", "Dev server", "Idle", "", bg=2),
    session("ffff0006", 6, "idle", "ml", "", "Ready", ""),
]
LOG = [{"k": "u", "t": "fix the failing tests in api/"},
       {"k": "c", "t": "\u0001Plan\u0001 I'll run the tests first, then fix \u0002test_login\u0002.\n- check \u0003auth\u0003 first\n- then the rest"},
       {"k": "t", "t": "Bash(pytest -q)"}, {"k": "r", "t": "2 failed, 14 passed"},
       {"k": "t", "t": "Read(api/auth.py)"}]


def status(sel="aaaa0001", sessions=None):
    ss = SESSIONS if sessions is None else sessions
    return {"t": "status", "sessions": ss, "sel": sel}


def one(state, **kw):
    """Only one session, in this state."""
    s = session("aaaa0001", 0, state, "money-mind", "Fix tests", **kw)
    return status(sessions=[s])


def feed(sel="aaaa0001", log=None):
    return {"t": "feed", "sid": sel, "full": LOG if log is None else log}


HELLO = {"t": "hello", "v": 5, "host": "MacBook", "time": 1727712000}
SETTINGS = {"t": "settings", "brightness": 80, "name": "Desk keypad"}
STATES = {
    "idle": {}, "thinking": {"title": "Thinking", "detail": "fix the failing tests in api/"},
    "tool": {"title": "Running", "detail": "pytest -q api/"}, "agent": {"sub": 1},
    "swarm": {"sub": 4}, "background": {"bg": 2},
    "attention": {"title": "Question", "detail": "Which database should the migration target?", "ago": 12},
    "done": {"title": "Finished", "detail": "All 16 tests pass.", "ago": 30},
    "error": {"title": "Error", "detail": "rate_limit_error: try again in 2 minutes"},
}
