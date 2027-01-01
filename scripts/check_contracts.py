"""Check the source-to-model review map, TLC configurations and trace coverage."""
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONTRACTS = json.loads((ROOT / "formal/contracts.json").read_text())


def check_events(model: str, trace: bytes) -> None:
    expected = set(CONTRACTS[model]["events"])
    observed = {json.loads(line)["event"] for line in trace.splitlines()}
    if expected != observed:
        raise ValueError(f"{model} trace coverage changed: missing {expected - observed}, "
                         f"unmapped {observed - expected}")


def config(name: str) -> str:
    # A deliberately small lint for the project's simple TLC configs.
    text = (ROOT / f"formal/{name}.cfg").read_text()
    text = "\n".join(line.split("\\", 1)[0] for line in text.splitlines())
    if re.search(r"\bCHECK_DEADLOCK\s+FALSE\b", text):
        raise ValueError(f"{name}: deadlock checking must remain enabled")
    return " ".join(text.split())


def invariants(text: str) -> set[str]:
    return set(text.split("INVARIANTS ")[1].split("PROPERT")[0].split())


def check(base: str = "") -> None:
    changed: set[str] = set()
    if base and base != "0" * 40:
        diff = subprocess.check_output(
            ["git", "diff", "--name-only", "--no-renames", base, "--"], cwd=ROOT, text=True
        )
        changed = set(diff.splitlines())

    for model, entry in CONTRACTS.items():
        for path in entry["implementation"] + entry["review"]:
            if not (ROOT / path).is_file():
                raise ValueError(f"Update formal/contracts.json: missing {path}")
        touched = changed.intersection(entry["implementation"])
        if touched and not changed.intersection(entry["review"] + ["formal/README.md"]):
            raise ValueError(f"{model}: {sorted(touched)} changed without a corresponding "
                             "spec/driver review. Update the mapping or document why "
                             "the abstraction is unchanged in formal/README.md.")
        spec = config(model)
        if "replay" not in entry:
            continue
        driver = config(entry["workload"]).replace(" SPECIFICATION ", " INIT ")
        replay = config(entry["replay"])
        if driver.partition(" INIT ")[0] != replay.partition(" INIT ")[0]:
            raise ValueError(f"{model}: generation and replay constants differ")
        required = invariants(spec)
        if required - invariants(driver) or (required | {"ReplayOK"}) - invariants(replay):
            raise ValueError(f"{model}: trace checks omit a model invariant or ReplayOK")

    periods = set()
    for name in ("Kernel", "KernelCases", "KernelTrace", "Timer"):
        period = re.search(r"\bQuantum = (\d+)\b", config(name))
        if not period:
            raise ValueError(f"{name}: missing scheduling quantum")
        periods.add(int(period[1]))
    if len(periods) != 1:
        raise ValueError(f"Inconsistent scheduling quanta: {periods}")
    print("PASS: contract paths, configuration and model coverage")


if __name__ == "__main__":
    check(*sys.argv[1:])
