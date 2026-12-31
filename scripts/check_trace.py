"""Generate a workload from TLC, execute it on x86, and replay observations in TLC."""
import re
import subprocess
import sys
from pathlib import Path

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


def replay(work: Path, build: Path, *, reject: bool = False) -> None:
    rc, output = tlc(work, build, "ELFTrace")
    violation = rc == 12 and "Invariant ReplayOK is violated" in output
    if not (violation if reject else rc == 0):
        raise RuntimeError(f"Unexpected replay result in {work}:\n{output}")
    print(f"PASS: {work.name} {'rejected by ReplayOK' if reject else 'matched Memory.Next'}")


def validate(build: Path, qemu: str) -> None:
    work = build / "trace"
    trace = capture(qemu, work / "hx_kernel", work / "actual")
    replay(work / "actual", build)
    if trace != capture(qemu, work / "hx_kernel", work / "repeat"):
        raise AssertionError("QEMU observations changed between identical runs")
    print(f"PASS: {len(trace.splitlines())} events reproduced byte-for-byte")
    capture(qemu, work / "hx_mutant", work / "second-fit")
    replay(work / "second-fit", build, reject=True)
    truncated = work / "truncated"
    truncated.mkdir(exist_ok=True)
    (truncated / "trace.ndjson").write_bytes(b"".join(trace.splitlines(True)[:-1]))
    replay(truncated, build, reject=True)


if __name__ == "__main__":
    root = Path(sys.argv[2]).resolve()
    if sys.argv[1] == "generate":
        generate(root)
    elif sys.argv[1] == "validate":
        validate(root, sys.argv[3])
    else:
        raise SystemExit("usage: check_trace.py generate BUILD | validate BUILD QEMU")
