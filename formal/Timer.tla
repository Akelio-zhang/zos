------------------------------ MODULE Timer ------------------------------
EXTENDS Naturals

\* Refine P0 Tick for a ring of tasks that may exit between interrupts.
\* Only IRQ0 is unmasked. Boot (0) never exits. New tasks have no IRQ frame.
CONSTANTS LastThread, Quantum, MaxTick
Threads == 0..LastThread
ASSUME /\ LastThread > 0 /\ Quantum > 1 /\ MaxTick % Quantum = 0

VARIABLES phase, current, ticks, enabled, inService, live, started, frames
vars == <<phase, current, ticks, enabled, inService, live, started, frames>>
Init ==
    /\ phase = "Run" /\ current = 0 /\ ticks = 0
    /\ enabled = TRUE /\ inService = FALSE
    /\ live = Threads /\ started = {0} /\ frames = {}

\* interrupt gate: save the interrupted context and clear EFLAGS.IF.
Enter ==
    /\ phase = "Run" /\ enabled /\ ~inService
    /\ inService' = TRUE /\ enabled' = FALSE
    /\ frames' = frames \cup {current} /\ phase' = "Handler"
    /\ UNCHANGED <<current, ticks, live, started>>

\* irq_dispatch increments ticks, acknowledges PIC1 and only then calls
\* threads_on_tick. The outgoing handler can remain suspended for a full lap.
AfterEOI == FALSE
Handle ==
    /\ phase = "Handler"
    /\ ticks' = IF ticks = MaxTick THEN 0 ELSE ticks + 1
    /\ inService' = AfterEOI /\ phase' = "Dispatch"
    /\ UNCHANGED <<enabled, current, live, started, frames>>

Successor ==
    LET later == {t \in live : t > current}
    IN IF later = {} THEN 0 ELSE CHOOSE t \in later : \A u \in later : t <= u

Dispatch ==
    /\ phase = "Dispatch"
    /\ current' = IF ticks % Quantum = 0 THEN Successor ELSE current
    /\ phase' = IF current' \in started THEN "Iret" ELSE "First"
    /\ UNCHANGED <<enabled, inService, ticks, live, started, frames>>

\* SYS_EXIT or a user fault unwinds this task without an IRQ acknowledgement.
\* Another task's suspended IRQ may return via this immediate schedule(0).
Leave ==
    /\ phase = "Run" /\ current # 0
    /\ enabled' = FALSE /\ live' = live \ {current}
    /\ started' = started \ {current} /\ current' = Successor
    /\ phase' = IF current' \in started THEN "Iret" ELSE "First"
    /\ UNCHANGED <<ticks, inService, frames>>

\* Both paths restore IF. Only the returning IRQ consumes a saved frame.
PopFrame == frames \ {current}
Return ==
    /\ phase \in {"First", "Iret"}
    /\ frames' = IF phase = "Iret" THEN PopFrame ELSE frames
    /\ started' = started \cup {current}
    /\ enabled' = TRUE /\ phase' = "Run"
    /\ UNCHANGED <<current, ticks, inService, live>>

Next == Enter \/ Handle \/ Dispatch \/ Return \/ Leave
Spec == Init /\ [][Next]_vars /\ WF_vars(Next)

AckBeforeDispatch == inService <=> (phase = "Handler")
InterruptMask == enabled <=> (phase = "Run")
FrameOwnership ==
    /\ 0 \in started /\ started \subseteq live /\ live \subseteq Threads
    /\ current \in live
    /\ (current \notin started) <=> (phase = "First")
    /\ frames = (IF phase = "Run" THEN started \ {current} ELSE started)
EveryFrameReturns == \A t \in Threads : (t \in frames) ~> (t \notin frames)
==========================================================================
