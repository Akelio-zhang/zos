------------------------------ MODULE Kernel ------------------------------
EXTENDS Naturals, Sequences, FiniteSets

\* Single CPU, one user thread per process. Boot is the permanent ring head.
CONSTANTS Procs, Directories, Boot, KernelDir, Nil, Quantum
Threads == Procs \cup {Boot}
ASSUME /\ Cardinality(Directories) >= Cardinality(Procs)
       /\ Boot \notin Procs /\ Nil \notin Threads
       /\ KernelDir \notin Directories /\ Nil \notin Directories \cup {KernelDir}
       /\ Quantum \in Nat /\ Quantum > 1

VARIABLES phase, target,                 \* control point and boot's handle
          queue, current, ticks,         \* scheduler (ticks modulo Quantum)
          published, status, result,     \* process handle, thread status, reap value
          dir, owned,                    \* private directory ID and allocation ledger
          cpu, active, cr3, esp0,        \* actual stack owner, VMM handle, hardware
          saved, entered                 \* suspended ESP0 owners and first-entry flag

process == <<published, status, result, dir, owned>>
context == <<cpu, active, cr3, esp0, saved, entered>>
vars == <<phase, target, queue, current, ticks, process, context>>

Directory(t) == IF t = Boot THEN KernelDir ELSE dir[t]
Allocated == {dir[p] : p \in Procs} \ {Nil}
Members == {queue[i] : i \in DOMAIN queue}
Runnable(t) == t = Boot \/ (t \in published /\ status[t] = Nil)

Init ==
    /\ phase = "Run" /\ target = Nil
    /\ queue = <<Boot>> /\ current = Boot /\ ticks = 0
    /\ published = {} /\ status = [p \in Procs |-> Nil] /\ result = Nil
    /\ dir = [p \in Procs |-> Nil] /\ owned = [p \in Procs |-> {}]
    /\ cpu = Boot /\ active = Boot /\ cr3 = KernelDir /\ esp0 = Boot
    /\ saved = [t \in Threads |-> Nil] /\ entered = {Boot}

\* process_spawn / elf_load. Failure before obtaining a directory stutters.
\* Each following acquisition can fail, including after loading the image.
Spawn(p, d) ==
    /\ phase = "Run" /\ current = Boot
    /\ p \notin published /\ dir[p] = Nil /\ d \notin Allocated
    /\ target' = p /\ phase' = "Load"
    /\ dir' = [dir EXCEPT ![p] = d]
    /\ owned' = [owned EXCEPT ![p] = {"directory"}]
    /\ UNCHANGED <<published, status, result, queue, current, ticks, context>>

Acquire(at, resource, after) ==
    /\ phase = at
    /\ \/ /\ phase' = after
          /\ owned' = [owned EXCEPT ![target] = @ \cup {resource}]
       \/ /\ phase' = "Destroy" /\ UNCHANGED owned
    /\ UNCHANGED <<target, published, status, result, dir, queue, current, ticks, context>>

\* allocate_thread links the TCB BEFORE thread_create_user fills the context.
\* On kernel stack allocation failure kfree(t) precedes image teardown.
FreeTCB(resources) == resources \ {"tcb"}
AllocateStack ==
    /\ phase = "Stack"
    /\ \/ /\ phase' = "Linked"
          /\ queue' = Append(queue, target)
          /\ owned' = [owned EXCEPT ![target] = @ \cup {"stack"}]
       \/ /\ phase' = "Destroy" /\ UNCHANGED queue
          /\ owned' = [owned EXCEPT ![target] = FreeTCB(@)]
    /\ UNCHANGED <<target, published, status, result, dir, current, ticks, context>>

Publish ==
    /\ phase = "Linked"
    /\ published' = published \cup {target}
    /\ target' = Nil /\ phase' = "Run"
    /\ UNCHANGED <<status, result, dir, owned, queue, current, ticks, context>>

\* SYS_EXIT and user #PF both return through user_leave -> thread_run.
Leave(code) ==
    /\ phase = "Run" /\ current # Boot
    /\ status' = [status EXCEPT ![current] = code]
    /\ phase' = "Schedule"
    /\ UNCHANGED <<target, published, result, dir, owned, queue, current, ticks, context>>

ReadStatus(p) ==
    /\ phase = "Run" /\ current = Boot /\ p \in published /\ status[p] # Nil
    /\ target' = p /\ result' = status[p] /\ phase' = "Unlink"
    /\ UNCHANGED <<published, status, dir, owned, queue, current, ticks, context>>

Unlink ==
    /\ phase = "Unlink"
    /\ queue' = SelectSeq(queue, LAMBDA t : t # target)
    /\ owned' = [owned EXCEPT ![target] = FreeTCB(@ \ {"stack"})]
    /\ published' = published \ {target}
    /\ saved' = [saved EXCEPT ![target] = Nil]
    /\ entered' = entered \ {target}
    /\ phase' = "Destroy"
    /\ UNCHANGED <<target, result, status, dir, current, ticks, cpu, active, cr3, esp0>>

\* Shared by failed spawn and successful reap. status retains the expected
\* value as a ghost until return; no freed TCB is read by the implementation.
Destroy ==
    /\ phase = "Destroy"
    /\ owned' = [owned EXCEPT ![target] = @ \ {"image", "directory"}]
    /\ dir' = [dir EXCEPT ![target] = Nil]
    /\ status' = [status EXCEPT ![target] = Nil]
    /\ result' = Nil /\ target' = Nil /\ phase' = "Run"
    /\ UNCHANGED <<published, queue, current, ticks, context>>

\* One Boot tick includes sti; hlt; cli. No IRQ during creation, reap,
\* interrupt dispatch, context switch or the first user_enter trampoline.
Interruptible == phase = "Run"
Tick ==
    /\ Interruptible
    /\ ticks' = (ticks + 1) % Quantum
    /\ phase' = IF ticks' = 0 THEN "Schedule" ELSE phase
    /\ UNCHANGED <<target, queue, current, process, context>>

\* schedule: traverse prev->next up to and including prev, skipping exited
\* entries. Like the C loop, this reads exited, NOT the publication flag.
Index(t) == CHOOSE i \in DOMAIN queue : queue[i] = t
NextThread ==
    LET i == Index(current)
        ring == SubSeq(queue, i + 1, Len(queue)) \o SubSeq(queue, 1, i)
    IN Head(SelectSeq(ring, LAMBDA t : t = Boot \/ status[t] = Nil))

Schedule ==
    /\ phase = "Schedule"
    /\ current' = NextThread
    /\ IF current' = current
          THEN /\ phase' = "Run" /\ UNCHANGED saved
          ELSE /\ phase' = "Activate"
               /\ saved' = [saved EXCEPT ![current] = esp0]
    /\ UNCHANGED <<target, queue, ticks, process, cpu, active, cr3, esp0, entered>>

\* Hardware writes are separate from the expected values in SpaceOK/StackOK.
LoadCR3 == Directory(current)
LoadESP0 == saved[current]
Activate ==
    /\ phase = "Activate"
    /\ active' = current /\ cr3' = LoadCR3
    /\ phase' = "Restore"
    /\ UNCHANGED <<target, queue, current, ticks, process, cpu, esp0, saved, entered>>

Restore ==
    /\ phase = "Restore"
    /\ esp0' = LoadESP0 /\ phase' = "Switch"
    /\ UNCHANGED <<target, queue, current, ticks, process, cpu, active, cr3, saved, entered>>

Switch ==
    /\ phase = "Switch"
    /\ cpu' = current
    /\ phase' = IF current \in entered THEN "Run" ELSE "FirstEntry"
    /\ UNCHANGED <<target, queue, current, ticks, process, active, cr3, esp0, saved, entered>>

FirstEntry ==
    /\ phase = "FirstEntry"
    /\ esp0' = cpu /\ entered' = entered \cup {cpu} /\ phase' = "Run"
    /\ UNCHANGED <<target, queue, current, ticks, process, cpu, active, cr3, saved>>

Next ==
    \/ \E p \in Procs : \E d \in Directories : Spawn(p, d)
    \/ Acquire("Load", "image", "Thread")
    \/ Acquire("Thread", "tcb", "Stack")
    \/ AllocateStack \/ Publish
    \/ Leave(0) \/ Leave(142)
    \/ \E p \in Procs : ReadStatus(p)
    \/ Unlink \/ Destroy
    \/ Tick \/ Schedule \/ Activate \/ Restore \/ Switch \/ FirstEntry

\* Boot may keep retrying allocations. Require ticks even if intermittently
\* enabled; weak fairness of Next excludes an indefinitely stalled CPU.
Spec == Init /\ [][Next]_vars /\ WF_vars(Next) /\ SF_vars(Tick)

BootOps == {"Load", "Thread", "Stack", "Linked", "Unlink", "Destroy"}
SwitchOps == {"Activate", "Restore", "Switch"}
TypeOK ==
    /\ phase \in BootOps \cup SwitchOps \cup {"Run", "Schedule", "FirstEntry"}
    /\ current \in Threads /\ cpu \in Threads /\ target \in Procs \cup {Nil}
    /\ ticks \in 0..(Quantum - 1) /\ published \subseteq Procs
    /\ status \in [Procs -> {Nil, 0, 142}] /\ result \in {Nil, 0, 142}
    /\ dir \in [Procs -> Directories \cup {Nil}]
    /\ saved \in [Threads -> Threads \cup {Nil}] /\ entered \subseteq Threads

QueueOK ==
    /\ Head(queue) = Boot /\ current \in Members /\ cpu \in Members
    /\ Cardinality(Members) = Len(queue)
    /\ Members = {Boot} \cup published \cup (IF phase = "Linked" THEN {target} ELSE {})
    /\ phase # "Schedule" => Runnable(current)

\* Check the scan by cyclic distance, including the no-switch case.
\* The outgoing thread is last in the ring, at distance Len(queue).
Distance(t) == ((Index(t) + Len(queue) - Index(cpu) - 1) % Len(queue)) + 1
RoundRobin == phase = "Schedule" =>
    LET chosen == NextThread
    IN \A t \in Members : Runnable(t) => Distance(chosen) <= Distance(t)

Full == {"directory", "image", "tcb", "stack"}
Ownership ==
    /\ (phase \in BootOps) <=> (target # Nil)
    /\ target # Nil => ((target \in published) <=> (phase = "Unlink"))
    /\ phase \in BootOps => (current = Boot /\ cpu = Boot)
    /\ \A p \in Procs :
        /\ (dir[p] # Nil) <=> (p \in published \/ p = target)
        /\ IF p # target THEN owned[p] = (IF p \in published THEN Full ELSE {})
           ELSE CASE phase = "Load" -> owned[p] = {"directory"}
                  [] phase = "Thread" -> owned[p] = {"directory", "image"}
                  [] phase = "Stack" -> owned[p] = Full \ {"stack"}
                  [] phase \in {"Linked", "Unlink"} -> owned[p] = Full
                  [] phase = "Destroy" -> owned[p] \in {{"directory"}, {"directory", "image"}}
                  [] OTHER -> FALSE
    /\ entered \subseteq published \cup {Boot}
    /\ \A t \in Threads \ entered : saved[t] = Nil

ReapOK ==
    /\ \A p \in Procs : status[p] # Nil =>
           (p \in published \/ (phase = "Destroy" /\ p = target))
    /\ phase = "Unlink" => (target \in published /\ status[target] # Nil)
    /\ IF phase \in {"Unlink", "Destroy"} THEN result = status[target] ELSE result = Nil

\* An exit cannot be undone or its status overwritten before collection.
PreserveExit == \A p \in Procs : status[p] # Nil =>
    (status'[p] = status[p] \/ (phase = "Destroy" /\ target = p /\ result = status[p]))
StatusStable == [][PreserveExit]_vars

SpaceOK ==
    /\ \A p, q \in Procs : p # q /\ dir[p] # Nil => dir[p] # dir[q]
    /\ active = (IF phase = "Activate" THEN cpu ELSE current)
    /\ cr3 = Directory(active) /\ cr3 # Nil
    /\ phase = "Destroy" => (active # target /\ cr3 # dir[target])

StackOK ==
    /\ phase \notin SwitchOps => cpu = current
    /\ phase = "Run" => (esp0 = current /\ current \in entered)
    /\ phase = "FirstEntry" => current \notin entered

NoStarvation == \A t \in Threads : Runnable(t) ~> (phase = "Run" /\ current = t)
BootOpCompletes == (target # Nil) ~> (target = Nil)
=============================================================================
