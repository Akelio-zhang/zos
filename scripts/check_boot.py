"""Check the actual VGA text console through QEMU's monitor."""
import json
import selectors
import subprocess
import sys
import tempfile
import time
from pathlib import Path

EXPECTED = {
    "normal": ["Hello, OS kernel!", "PIT: ", "PMM: ", "VMM: ", "Heap: ", "Threads: ",
               "Address spaces: Ring 3 data isolated", "Address spaces: frames reclaimed",
               "Ring 3: syscall write", "CPU exception 14: error=0x5",
               "Ring 3: fault isolated", "CPU exception 14: error=0x5",
               "User tasks: preempted, resumed, fault isolated, frames reclaimed",
               "hello ZOS", "echo: exit 0",
               "again", "echo: exit 0", "CPU exception 14: error=0x5",
               "ELF: concurrent execution, rollback and reap verified", "ZOS ready"],
    "pressure": [
        "Hello, OS kernel!",
        "PMM: ",
        "Threads: ",
        "Pressure: six allocation failures, rollback and retry verified",
    ],
    "exceptions": [
        "Hello, OS kernel!",
        "CPU exception 3: error=0x0",
        "Returned from breakpoint",
        "CPU exception 13: error=0x30",
        "*** System panic: Unhandled CPU exception",
    ],
}


class Monitor:
    def __init__(self, guest, selector):
        self.guest = guest
        self.selector = selector
        self.pending = bytearray()
        selector.register(guest.stdout, selectors.EVENT_READ)

    def read(self):
        deadline = time.monotonic() + 2
        while b"\n" not in self.pending:
            remaining = deadline - time.monotonic()
            if remaining <= 0 or not self.selector.select(remaining):
                raise TimeoutError("Timed out reading QEMU monitor")
            data = self.guest.stdout.read1(4096)
            if not data:
                raise RuntimeError("QEMU closed the monitor")
            self.pending.extend(data)
        line, _, self.pending = self.pending.partition(b"\n")
        return json.loads(line)

    def command(self, name, **arguments):
        request = {"execute": name, "arguments": arguments}
        self.guest.stdin.write(json.dumps(request).encode() + b"\n")
        self.guest.stdin.flush()
        while True:
            reply = self.read()
            if "return" in reply:
                return reply["return"]
            if "error" in reply:
                raise RuntimeError(reply["error"])


def check(qemu, kernel, mode):
    with tempfile.TemporaryDirectory(prefix="zos-") as directory:
        dump = Path(directory) / "vga"
        with subprocess.Popen([
            qemu, "-kernel", kernel, "-display", "none", "-serial", "none",
            *(["-m", "8M"] if mode == "pressure" else []),
            "-monitor", "none", "-nic", "none", "-no-reboot", "-qmp", "stdio",
        ], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as guest:
            try:
                with selectors.DefaultSelector() as selector:
                    qmp = Monitor(guest, selector)
                    if "QMP" not in qmp.read():
                        raise RuntimeError("Missing QMP greeting")
                    qmp.command("qmp_capabilities")
                    deadline = time.monotonic() + 10
                    while time.monotonic() < deadline:
                        qmp.command("pmemsave", val=0xB8000, size=4000,
                                    filename=str(dump))
                        chars = dump.read_bytes()[::2].decode("ascii", "replace")
                        screen = "\n".join(
                            chars[i:i + 80].rstrip() for i in range(0, 2000, 80)
                        ).strip()
                        registers = qmp.command("human-monitor-command",
                                                **{"command-line": "info registers"})
                        if "HLT=1" in registers:
                            lines = iter(screen.splitlines())
                            def matches(line, expected):
                                if expected in {"hello ZOS", "again", "echo: exit 0"}:
                                    return line == expected
                                return line.startswith(expected)

                            # Concurrent echo and fault may finish in either order.
                            if (mode == "normal" and
                                    "concurrent ELF" not in screen.splitlines()):
                                time.sleep(0.05)
                                continue
                            if all(any(matches(line, s) for line in lines)
                                   for s in EXPECTED[mode]):
                                forbidden = "ZOS ready" if mode == "exceptions" else "System panic:"
                                if (forbidden not in screen and
                                        (mode != "normal" or any(
                                            line.startswith("PIT: ") and
                                            line.split()[1].isdigit() and
                                            int(line.split()[1]) >= 4
                                            for line in screen.splitlines()
                                        ))):
                                    print(f"{mode}: PASS")
                                    return
                        time.sleep(0.05)
                    raise AssertionError(f"{mode}: unexpected VGA output:\n{screen}")
            finally:
                if guest.poll() is None:
                    guest.terminate()
                    try:
                        guest.wait(timeout=2)
                    except subprocess.TimeoutExpired:
                        guest.kill()


if __name__ == "__main__":
    check(*sys.argv[1:])
