"""Generate a workload from TLC, execute it on x86, and replay observations in TLC."""
import json
import re
import subprocess
import sys
from pathlib import Path

from check_contracts import check_events

ROOT = Path(__file__).resolve().parents[1]


def tlc(work: Path, build: Path, module: str, *options: str) -> tuple[int, str]:
    result = subprocess.run(
        ["sh", ROOT / "scripts/tlc.sh", build / "tla", "-config",
         ROOT / f"formal/{module}.cfg", *options, module],
        cwd=work, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        timeout=90, check=False,
    )
    (work / f"{module}.log").write_text(result.stdout)
    return result.returncode, result.stdout


def generate(build: Path) -> None:
    work = build / "trace"
    work.mkdir(parents=True, exist_ok=True)
    rc, output = tlc(work, build, "ELFCases", "-userFile", "cases.txt")
    if rc:
        raise RuntimeError(output)
    # Forward only the inputs. No model-predicted states are compiled into C.
    rows = []
    for line in (work / "cases.txt").read_text().splitlines():
        case = re.fullmatch(r'<<"ZOS", (\d+), (\d+), (\d+), "\w+", "\w+">>', line)
        if not case:
            raise ValueError(f"Malformed test vector: {line}")
        rows.append("    {" + ", ".join(case.groups()) + "},\n")
    if not rows or len(set(rows)) != len(rows):
        raise ValueError("Missing or duplicate TLC test vectors")
    (work / "cases.inc").write_text("".join(sorted(rows)))
    print(f"TLC generated {len(rows)} ELF workloads: {work / 'cases.txt'}")


def generate_kernel(build: Path) -> None:
    work = build / "schedule"
    work.mkdir(parents=True, exist_ok=True)
    rc, output = tlc(work, build, "KernelCases", "-userFile", "cases.txt")
    if rc:
        raise RuntimeError(output)
    rows = []
    for line in (work / "cases.txt").read_text().splitlines():
        case = re.fullmatch(r'<<"BOOT", (\d+), "(\w+)", (\d+), (\d+)>>', line)
        if not case or int(case[1]) != len(rows) + 1:
            raise ValueError(f"Malformed or unordered Boot command: {line}")
        rows.append(f"    {{{case[2]}, {case[3]}, {case[4]}}},\n")
    if not rows:
        raise ValueError("Empty TLC schedule")
    (work / "plan.inc").write_text("".join(rows))
    print(f"TLC generated {len(rows)} Boot commands: {work / 'cases.txt'}")


def capture(qemu: str, kernel: Path, work: Path) -> bytes:
    work.mkdir(parents=True, exist_ok=True)
    result = subprocess.run(
        [qemu, "-kernel", kernel, "-m", "8M", "-smp", "1", "-accel", "tcg",
         "-icount", "shift=0,align=off,sleep=off", "-display", "none", "-nic", "none",
         "-serial", "none", "-monitor", "none", "-no-reboot", "-debugcon", "stdio",
         "-device", "isa-debug-exit,iobase=0xf4,iosize=0x04"],
        stdout=subprocess.PIPE, cwd=work, timeout=30, check=False,
    )
    (work / "trace.ndjson").write_bytes(result.stdout)
    # isa-debug-exit encodes guest value zero as host exit status 1.
    if result.returncode != 1 or not result.stdout.endswith(b"\n"):
        raise RuntimeError(f"Incomplete QEMU run ({result.returncode}): {work}")
    return result.stdout


def replay(work: Path, build: Path, module: str, *, reject: bool = False) -> None:
    rc, output = tlc(work, build, module)
    violation = rc == 12 and "Invariant ReplayOK is violated" in output
    if not (violation if reject else rc == 0):
        raise RuntimeError(f"Unexpected replay result in {work}:\n{output}")
    print(f"PASS: {module}/{work.name} {'rejected by ReplayOK' if reject else 'matched'}")


def validate(build: Path, qemu: str, *, kernel: bool) -> None:
    work = build / ("schedule" if kernel else "trace")
    module = "KernelTrace" if kernel else "ELFTrace"
    mutant = "wrong-status" if kernel else "second-fit"
    trace = capture(qemu, work / "hx_kernel", work / "actual")
    replay(work / "actual", build, module)
    check_events("Kernel" if kernel else "Memory", trace)
    if trace != capture(qemu, work / "hx_kernel", work / "repeat"):
        raise AssertionError("QEMU observations changed between identical runs")
    print(f"PASS: {len(trace.splitlines())} events reproduced byte-for-byte")
    capture(qemu, work / "hx_mutant", work / mutant)
    replay(work / mutant, build, module, reject=True)

    def reject_trace(name: str, data: bytes) -> None:
        bad = work / name
        bad.mkdir(exist_ok=True)
        (bad / "trace.ndjson").write_bytes(data)
        replay(bad, build, module, reject=True)

    reject_trace("truncated", b"".join(trace.splitlines(True)[:-1]))
    if kernel:
        # Test the observation mapping separately from the link-time mutant.
        for field in ("cr3", "esp0"):
            rows = [json.loads(line) for line in trace.splitlines()]
            resumed = next(r for r in rows if r["event"] == "Switch" and r["esp0"])
            resumed[field] = 0
            reject_trace("bad-" + field, "".join(json.dumps(r) + "\n" for r in rows).encode())


if __name__ == "__main__":
    root = Path(sys.argv[2]).resolve()
    if sys.argv[1] == "generate":
        generate(root)
    elif sys.argv[1] == "generate-kernel":
        generate_kernel(root)
    elif sys.argv[1] in {"validate", "validate-kernel"}:
        validate(root, sys.argv[3], kernel=sys.argv[1] == "validate-kernel")
    else:
        raise SystemExit("usage: check_trace.py generate[-kernel] BUILD | validate[-kernel] BUILD QEMU")
