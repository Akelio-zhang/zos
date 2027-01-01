# TLA+ checks for boot-owned user processes

Run `make check-tla` from the repository root (JDK 21, `curl`, `shasum`).
The first run fetches the official TLA+ tools 1.8.0 release; the runner
checks its SHA-256 on every run. No JAR is committed. To run offline, put
the same release JAR at `build/tla/tla2tools-1.8.0.jar` first.

`make verify` also runs the existing `make check` on the compiled kernel.
The standalone P0/P1 job needs no compiler. The QEMU job also runs P2 with Java.
Use `make check-tla-p1` for the smaller memory and timer checks alone.

## P0: scheduler, process lifetime and context switch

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

## P0 counterexamples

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

## P0 assumptions and limits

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

## P1: PMM and ELF rollback

`Memory.tla` expands the image resource in P0. Two reusable handles compete
for nine usable frames out of twelve. Reserved pages model the result of
boot memory-map filtering, not Multiboot parsing. A first-fit PMM bitmap is
checked against the references held by each address space. Even duplicate
references within one space violate `FrameAccounting`. `residue` tracks
possible previous-owner contents, not bytes written by the active owner.

The modeled loader acquires a directory, a text frame, the user page table,
an optional BSS frame and the user stack. It can fail at every acquisition
or while filling argv. If the table allocation fails, the still-unmapped
text frame must be freed locally by `address_space_map_user`; it cannot be
found by the later page-table walk. The checks require exact reclamation
and unchanged peer mappings. They do not validate arbitrary ELF bytes,
segment permissions or user stack layout.

`make check-pressure` tests the implementation with a separate 8 MiB QEMU
boot. The counter ELF has BSS and needs five image frames plus a thread
stack. Real exhaustion exercises all six allocation failures. The test
also passes a null argv element after stack allocation, checks the entire
kernel heap is available, retries the same process, and verifies execution
and teardown. The ordinary PMM smoke test checks every byte on frame reuse.

## P1: PIT interrupt return

`Timer.tla` expands P0's tick with Boot and two initially unstarted tasks.
An interrupt gate clears IF. PIC1 must receive EOI before scheduling;
a suspended handler resumes via its own saved frame, while a new task
takes the first-entry path. A user exit or fault can also resume another
task's handler. Every pending frame must eventually return under continued
CPU/timer progress. A small counter wraps from 15 to 0 to include consecutive
scheduling ticks (both divisible by five), as at the 32-bit PIT count wrap.
Other IRQs, nested faults and hardware timing are outside the model.

The pressure kernel samples the real IRQ0 in-service bit before and after
EOI in `kernel/x86/irq.c`. The two P1 models are checked independently;
no mechanical refinement proof connects them to P0 or the implementation.

## P1 counterexamples

| Override module | Injected error | Required detector |
| --- | --- | --- |
| `MemoryFaults` | `UseReserved` allows reserved frames | `ReservedSafe` |
| `MemoryFaults` | `SkipZero` omits clearing | `ZeroOnReuse` |
| `MemoryFaults` | `LeakPending` loses an unmapped text frame | `FrameAccounting` |
| `TimerFaults` | `MissEOI` leaves IRQ0 in service | `AckBeforeDispatch` |
| `TimerFaults` | `DropSuspended` discards other handlers' frames | `FrameOwnership` |

## P2.1: ELF allocation traces against Memory.Next

Run `make check-elf-trace` with the normal kernel toolchain, Python 3, QEMU
and the TLC prerequisites above. It is part of `make verify` and CI.
Only the separate trace build uses `ZOS_TEST_TRACE`; no debug-port writes
or test driver are linked into the normal kernel.

1. **Generate.** `ELFCases.tla` extends `Memory`. Its `CaseStep` intersects
   `Next` with the workload: echo skips BSS, counter needs it, allocation
   only fails at exhaustion, and a null argv element aborts at Args.
   TLC emits a vector on a reachable failure or publication edge, not on
   initialization. The 14 cases cover 0–5 free frames for both images and
   invalid argv at budget 5. Only the inputs go into `build/trace/cases.inc`.
2. **Execute.** `tests/elf_trace.c` runs the linked ELF loader with one CPU,
   IRQs off, 8 MiB, and a known pool released from the real PMM. QEMU TCG
   with fixed instruction counting writes NDJSON via port 0xe9. A second
   boot must produce identical bytes. This checks reproducibility for this
   workload, not arbitrary interrupt or SMP schedules.
3. **Replay.** TLC reads `actual/trace.ndjson` directly through the Json
   module. `ELFTrace.tla` starts a separate cursor for each input and
   compares each observation to the unique constrained model successor.
   No Python code implements allocation or checks the transition rules.
   Every trial must be present, in order within that trial, and end after
   exactly one teardown. Only that terminal state permits stuttering.

### Observation mapping

| Event | Instrumentation | Model transition |
| --- | --- | --- |
| Begin / Release | test driver, before load / explicit teardown | Begin(1) |
| Directory, Text, Table, Data, Stack | `kernel/mm/vmm.c`, just after allocation, before initialization | Allocate |
| Abort | directory allocation failure or `elf_load` fail label **after** local mapping rollback | Abort |
| Publish | successful `elf_load` return | Publish |
| Destroy | failed return or completed explicit teardown | Destroy |

The first observation fixes the sorted physical addresses of the free
pool. Frame i in the model means pool[i], **not** the i-th address returned
by the allocator. The runner samples the PMM busy bits (mask bit i-1), free
count, returned frame and its zero contents, private directory, hardware
CR3, VMM active directory and IF at the boundaries above. Destroy groups the
internal page frees into one transition. These checks do not cover every
intermediate write, PTE permission, ELF byte, user execution or scheduler
transition. Changing ELF layout or allocator policy requires reviewing the
mapping and the workload restriction, not just regenerating expected output.

### Failure triage

Open `build/trace/actual/ELFTrace.log` and search for `expected` and
`observed`. The trial is [0 for echo or 1 for counter, budget, bad argv];
step numbers start at 1. The first-fit negative control links
`tests/second_fit.c` with `--wrap=pmm_alloc` into a separate kernel. With
two frames available it returns the second one, preserving the free count.
Both this actual code deviation and a missing final event must violate
`ReplayOK`; parser errors or QEMU crashes do not count. Their logs are
under `build/trace/second-fit/` and `build/trace/truncated/`.

Replay a saved run without rebuilding (from the repository root):

    (cd build/trace/actual && sh ../../../scripts/tlc.sh ../../tla \
        -config ../../../formal/ELFTrace.cfg ELFTrace)

## P2.2–P2.4: process and preemption replay

Run `make check-schedule` (also in `make check-trace` and `make verify`).
The `ZOS_TEST_SCHEDULE` build has a separate Boot driver. It does not
replace the scheduler, CPU interrupt gates, PIT, ELF loader or Ring-3 code.
It uses QEMU TCG with one CPU and fixed instruction counting. The runner
requires two boots of the same binary to produce identical NDJSON.

`KernelCases.tla` constrains `Kernel!Next` to the finite workload in
`Plan`. TLC checks each reachable command boundary and emits the Boot
commands into `build/schedule/cases.txt`. The compiled inputs are commands,
slots and tick budgets, **not** the expected queue, execution order or
register values. The plan covers the following cases:

- Exhaust the heap after a successful ELF load, leave exactly four frames
  so echo cannot allocate a kernel stack, and reject invalid argv.
- Launch two non-yielding counters and a task that faults in Ring 3. Run
  through a second rotation before reaping the faulted thread.
- Stop counters independently, reuse a reaped slot for echo, and schedule
  with only Boot left. Repeat with a different queue and exit order.

A Pulse makes Boot execute one quantum of `sti; hlt; cli` waits. A nonzero
slot also sets its counter's stop flag before waiting. Ring-3 ticks happen
on the PIT, **in addition** to Boot's waits. Short-lived tasks are expected
to exit before the next timer tick. This controlled workload tests the real
switch paths, not every instruction-level interleaving. P0 explores alternate
abstract schedules separately. Arbitrary timing, SMP, PIT rollover during
the trace and instruction-level refinement remain outside the replay claim.

### From actual state to Kernel.Next

`KernelTrace.tla` checks one record per constrained transition. The command
index advances only on return to a Boot boundary. The cursor must consume
the entire log and finish with no live handles. No dropped events or extra
stuttering steps are allowed. Slot 0 is Boot; 1–3 are stable process handles;
9 represents Nil. Counters use a zero return tag and user #PF produces 142.

| Observation | Where it comes from | What replay checks |
| --- | --- | --- |
| Spawn through Publish or rollback | VMM, ELF, allocator, process driver | Directory acquisition, image/TCB/stack outcome, actual ring before publication, handle after return. |
| Tick, Leave, ReadStatus, Unlink, Destroy | IRQ path, thread return, process teardown and caller | PIT count and interrupted privilege, exited status, actual returned status, queue removal and resource ownership. |
| Schedule, Skip, Activate, Restore | Between operations in `schedule` | Next runnable thread, active directory, hardware CR3 and TSS.ESP0, with IF clear. |
| Switch, FirstEntry | Returning stack or new trampoline, then first trap from Ring 3 | Actual ESP stack owner, restored ESP0, and first-entry ESP0 before the trap changes state. |

The actor IDs come from the circular list and published thread pointers.
Only a still-unpublished node uses the in-flight slot. Physical directory
and stack identities are bound at Spawn and Linked, checked for alignment
and uniqueness, and discarded at teardown. The first Ring-3 trap binds
the exact ESP0 inside its stack. Re-entry must restore that same value.
Boot and an unentered thread initially have zero ESP0. Frame counts and
heap reclamation are checked independently in the driver.

Inspect `build/schedule/actual/trace.ndjson` and `KernelTrace.log`.
A linker-wrapped `process_reap` that changes 142 to 0 must be rejected
even though it frees all resources. The other negative runs remove the
last record or alter CR3 or ESP0 in a **copy** of a resume observation.
A timeout, QEMU crash or TLC parse error is not an expected violation.

    (cd build/schedule/actual && sh ../../../scripts/tlc.sh ../../tla \
        -config ../../../formal/KernelTrace.cfg KernelTrace)

## P2.5: detecting drift

`formal/contracts.json` maps covered source files to their review files
and expected event vocabulary. `make check-contracts` checks file presence,
model/driver invariant parity, case/replay constants, deadlock checking
and the common scheduling quantum. Both trace tests check their observed
event sets against this map **after** actual TLC replay.

For a change review, use `make check-contracts CONTRACT_BASE=origin/master`.
CI supplies the pull-request base or pre-push commit. Changes to a mapped
source require a corresponding spec/driver review, or an explanation here
if the abstraction remains unchanged. The path check is a review reminder:
it cannot evaluate a justification or prove semantic equivalence. Keep
the map current when moving code or adding new subsystem boundaries.

## M7: blocked threads, Boot waits and PIT sleep

Baseline ffcd90ac49e6a7d0ee2d8159a8330df4522e1166. The P0 Kernel and P1
Timer models retain their original nonblocking workloads and assumptions.
Their trace drivers never block Boot. Wait.tla separately projects the
scheduler ring onto Boot (0), up to two workers (1, 2) and fallback idle
(3). The projections do not prove a composition with CR3 or IRQ frames.

The race is Boot checking a live target, losing the CPU to the target's
exit, then registering too late. Check, Register and Block are separate
actions. With IF clear the scheduler cannot intervene. LostSignal permits
the intervening dispatch, yielding NoLostWake. Exit publishes 0 or 142
before Wake, and Collect consumes the status once per Join episode.
RunBlocked violates PickOK, WrongHead violates QueueOK and EarlyTimer
violates TimerOK. See build/tla/<mutant>.log after make check-tla.

Gate models FIFO registration, rechecks and individual dequeues, allowing
more interleavings than a masked broadcast. Sleep and Timers bound each
participant to one countdown (4 means unused, 3 or 2 is the initial delay).
Pulse abstracts one acknowledged PIT tick while sleepers exist. Due threads
wake in ring order before further dispatch. Schedule opportunities abstract
the five-tick quantum. Deadlock checking stays enabled. Strong fairness
per event kind assumes recurring scheduling opportunities, timer delivery,
a cooperating producer and eventual target exit in these finite workloads.
Service checks runnable progress, GateProgress checks eventual resumption,
and Progress checks join and timer completion. No eventual exit is claimed
for arbitrary programs. The model omits allocation, instruction timing,
nested interrupts, cancellation and concurrent reapers.

make check-wait runs tests/wait_trace.c twice under deterministic QEMU.
Only ZOS_TEST_WAIT emits records. Dispatch observes the selected thread
before the stack switch. Each masked event records the actor or selected
CPU, payload and actual blocked mask. WaitTrace applies the same Step
relation to every record and requires a completed episode at EOF.
build/wait/actual/trace.ndjson contains the whole run. Per-case trace.ndjson
and WaitTrace.log live under build/wait/{sender,fifo,normal,fault,late,
idle,shared}. They exercise peer wake, requeue and broadcast, normal and
faulting joins, exit before wait, idle wake and simultaneous expiry.
lost-wake, truncated and wrong-mask must fail ReplayOK. The test also checks
stack data, zero sleep, repeated wait, free frames and heap coalescing.
