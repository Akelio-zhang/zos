"""Replay independent Boot workloads against Wait.Step with observed ring masks."""
import json
import sys
from pathlib import Path

from check_contracts import check_events
from check_trace import capture, replay


def validate(build: Path, qemu: str) -> None:
    root = build / "wait"
    trace = capture(qemu, root / "hx_kernel", root / "actual")
    if trace != capture(qemu, root / "hx_kernel", root / "repeat"):
        raise ValueError("Non-reproducible wait trace")
    cases = {}
    modes = iter([("sender", "Gate"), ("fifo", "Gate"), ("normal", "Join"),
                  ("fault", "Join"), ("late", "Join"), ("idle", "Sleep"),
                  ("shared", "Timers")])
    events = []
    for raw in trace.splitlines():
        row = json.loads(raw)
        if "mode" in row:
            name, mode = next(modes)
            if row != {"mode": mode}:
                raise ValueError(f"Unexpected wait case {row}")
            cases[name] = [row]
        else:
            events.append(raw)
            cases[name].append(row)
    if list(modes) or any(len(rows) < 2 for rows in cases.values()):
        raise ValueError("Incomplete wait workloads")
    check_events("Wait", b"\n".join(events))

    # Require the distinct interleavings even when the event vocabulary is unchanged.
    for name, status, blocks in [("normal", 0, True), ("fault", 142, True),
                                 ("late", 142, False)]:
        rows = cases[name][1:]
        if (rows[-1]["event"], rows[-1]["v"]) != ("Collect", status) or (
                any(r["event"] == "Block" for r in rows) != blocks):
            raise ValueError(f"Missing wait path: {name}")
    for name, expected in [("fifo", [1, 2, 1]), ("shared", [1, 2, 0])]:
        if [r["v"] for r in cases[name][1:] if r["event"] == "Wake"] != expected:
            raise ValueError(f"Wrong wake order: {name}")
    if not any(r.get("blocked") == 7 and r["cpu"] == 3 for r in cases["shared"]):
        raise ValueError("Idle did not run with all three sleepers")
    if not any(r.get("event") == "Wake" and r["cpu"] == 2 for r in cases["sender"]):
        raise ValueError("Missing peer wake")

    def verify(name, rows, reject=False):
        path = root / name
        path.mkdir(exist_ok=True)
        (path / "trace.ndjson").write_text("".join(json.dumps(r) + "\n" for r in rows))
        replay(path, build, "WaitTrace", reject=reject)

    for name, rows in cases.items():
        verify(name, rows)
    verify("lost-wake", [r for r in cases["fault"] if r.get("event") != "Wake"], True)
    verify("truncated", cases["idle"][:-1], True)
    verify("wrong-mask", [dict(r, blocked=0) if r.get("event") == "Block" else r
                          for r in cases["fifo"]], True)
    print(f"PASS: {len(events)} wait events reproduced, {len(cases)} cases")


if __name__ == "__main__":
    validate(Path(sys.argv[1]).resolve(), sys.argv[2])
