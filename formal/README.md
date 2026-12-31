# P0: boot-owned user processes

Run `make check-tla` from the repository root (JDK 21, `curl`, `shasum`).
The first run fetches the official TLA+ tools 1.8.0 release; the runner
checks its SHA-256 on every run. No JAR is committed. To run offline, put
the same release JAR at `build/tla/tla2tools-1.8.0.jar` first.

`make verify` also runs the existing `make check` on the compiled kernel.
The CI jobs are independent so the QEMU job does not need Java.

## What is checked

`Kernel.cfg` gives TLC one CPU, Boot, three reusable process handles, three
interchangeable private directory IDs and the kernel directory. The global
PIT count is taken modulo five, not reset on exit. TLC explores reachable
states until the queue empties, with deadlock checking enabled. The model
can spawn, fail, retry, exit, fault, reap and reuse handles indefinitely.

| Source | Actions | Checks |
| --- | --- | --- |
| `kernel/sched/thread.c`, `kernel/x86/irq.c` | `Tick`, `Schedule` | `QueueOK`, `RoundRobin`, `NoStarvation`: a unique ring rooted at Boot, skip exited threads, first eligible successor by cyclic distance, eventual service. |
| `kernel/user/process.c`, `kernel/user/elf_user.c`, `kernel/sched/thread.c` | `Spawn`, `Acquire`, `AllocateStack`, `Publish`, `Leave`, `ReadStatus`, `Unlink`, `Destroy` | `Ownership`, `ReapOK`, `StatusStable`, `BootOpCompletes`: no orphaned resources at return, collect the right status only after exit, finish started boot operations. |
| `kernel/mm/vmm.c`, `kernel/sched/thread_switch.s`, `kernel/x86/user_enter.s` | `Activate`, `Restore`, `Switch`, `FirstEntry` | `SpaceOK`, `StackOK`: distinct live directories, no active teardown, CR3 tracks the active handle and the restored stack belongs to the running thread. |

The model separates the scheduler's `current` from the actual kernel stack
owner `cpu`. During a switch, `current` changes **before** CR3, TSS.ESP0
and ESP. The intermediate mismatch is legal only inside the masked switch.
A fresh thread has no saved ESP0: `user_enter` sets it before the first user
instruction. Boot's ESP0 is an opaque saved value, not a Ring-3 entry stack.

`Linked` models `allocate_thread` appending a thread before its user entry
context is filled. Boot alone creates/reaps, with IRQs off. Boot may take a
tick via `sti; hlt; cli` between operations. The kernel asserts the IRQ,
Boot, CR3 and resumed-context contracts at corresponding boundaries.

## Counterexamples

`Faults.tla` supplies one TLC operator override per negative run. Each run
must fail with TLC's invariant-violation exit code **and** the expected
invariant name. A different failure does not count. Open the corresponding
`build/tla/<fault>.log` to read the sequence of states from initialization.

| Fault | Expected detector |
| --- | --- |
| `EarlyIRQ`: allow a scheduling tick before publication | `QueueOK` |
| `IgnoreExit`: select the next node without skipping exited threads | `QueueOK` |
| `LeakTCB`: omit the thread-object free | `Ownership` |
| `StaleCR3`: change the VMM handle without reloading CR3 | `SpaceOK` |
| `StaleESP0`: leave the previous ESP0 installed on resume | `StackOK` |

## Assumptions and limits

- `WF_vars(Next)` excludes an indefinitely stalled CPU. `SF_vars(Tick)`
  requires timer progress even if Boot keeps retrying operations between
  interrupt windows. No fairness is assumed for a particular process.
  A running task need not exit, and Boot need not request a reap.
- A process has one thread borrowing its private space. Directory allocation
  can pick any free ID. Pre-allocation failures leave the state unchanged.
  Image, TCB and kernel-stack allocation can each fail; the ledger counts an
  image as one resource, not individual ELF pages. Exit codes 0 and 142
  represent a normal exit and a user page fault.
- This is a finite design check, not a proof of C/assembly refinement. It
  abstracts the linked list as a sequence, omits PIT counter wraparound,
  and does not model individual PTEs, frame allocation, user memory contents,
  instruction-level traps, other kernel workers or standalone Boot probes.
  Keep `Kernel.tla` and the C assertions in sync when these contracts change.
