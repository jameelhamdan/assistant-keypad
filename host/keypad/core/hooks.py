"""Claude Code hooks. They tell the agent where each session is in its turn; the
transcript (core/transcript.py) fills in tools, subagents and background work.
Every hook answers {} at once ("no decision"), except PermissionRequest: it waits
for yes / no on the keypad (Agent.decide) and falls back to {} (the terminal asks)."""

from __future__ import annotations

from typing import TYPE_CHECKING, Any

from .ctx import Ctx
from .sessions import ENDED, THINKING
from .text import clip, redact, s, summarize, tool_name

if TYPE_CHECKING:
    from .agent import Agent

# Notification types that mean Claude Code waits for you (others, like idle reminders, change nothing).
ATTENTION_NOTICES = {"permission_prompt", "elicitation_dialog"}


def is_usage_limit(kind: str, why: str) -> bool:
    """The turn stopped because the plan's usage (or the rate limit) ran out."""
    text = f"{kind} {why}".lower()
    return any(w in text for w in ("rate_limit", "rate limit", "usage limit", "limit reached", "quota"))


class Hooks:
    def __init__(self, agent: Agent):
        self.a = agent

    def hook(self, ctx: Ctx, event: str, payload: dict[str, Any]) -> dict[str, Any]:
        try:
            return self._hook(ctx, event, payload or {}) or {}
        except Exception:
            self.a.log.exception("hook handler failed (%s)", event)
        return {}

    def _hook(self, ctx: Ctx, event: str, p: dict[str, Any]) -> dict[str, Any] | None:
        a = self.a
        sid = clip(s(p, "session_id"), 64) or "unknown"
        cwd = s(p, "cwd")
        tool = s(p, "tool_name")
        inp = p.get("tool_input") if isinstance(p.get("tool_input"), dict) else {}
        loc = p.get("locator") if isinstance(p.get("locator"), dict) else {}

        if event == "SessionStart":
            a.sessions.start(sid, cwd, loc)
        else:
            a.sessions.set_cwd(sid, cwd)
            a.sessions.set_locator(sid, loc)
        a.sessions.set_transcript(sid, s(p, "transcript_path"))
        if "permission_mode" in p:
            a.sessions.set_mode(sid, s(p, "permission_mode"))

        if event == "SessionStart":
            a.sync(sid)  # whatever the transcript holds now is history; what follows is live
        elif event == "SessionEnd":
            a.sessions.touch(sid, ENDED, "Session ended", clip(s(p, "reason"), 160), cwd)
            a.forget(sid)
        elif event == "UserPromptSubmit":
            a.sessions.touch(sid, THINKING, "Thinking", clip(redact(s(p, "prompt")), 160), cwd)
        elif event == "PreToolUse" and tool == "AskUserQuestion":
            qs = inp.get("questions") if isinstance(inp.get("questions"), list) else []
            q = s(qs[0], "question") if qs and isinstance(qs[0], dict) else ""
            a.attention(sid, "Question", clip(redact(q), 160), cwd)
        elif event == "PermissionRequest" and tool != "AskUserQuestion":
            agent = s(p, "agent_type")
            what = f"{tool_name(tool)}: {summarize(tool, inp)}"
            return a.decide(ctx, sid, "Permission", clip(redact(f"[{agent}] {what}" if agent else what), 160), cwd)
        elif event == "Notification" and s(p, "notification_type") in ATTENTION_NOTICES:
            a.attention(sid, "Needs you", clip(redact(s(p, "message")), 160), cwd)
        elif event == "Stop":
            a.sync(sid)  # Claude's last message is in the feed first
            a.finished(sid, clip(redact(s(p, "last_assistant_message")), 160), cwd)
        elif event == "StopFailure":
            why = s(p, "error") or s(p, "error_type")
            a.failed(sid, clip(redact(why), 160), cwd, limit=is_usage_limit(s(p, "error_type"), why))
        return None

