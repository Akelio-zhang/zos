--------------------------- MODULE KernelTrace ---------------------------
EXTENDS KernelCases, Json

Log == ndJsonDeserialize("trace.ndjson")
ASSUME Len(Log) > 0
KernelBase == Log[1].cr3
VARIABLES cursor, clock, bases, stacks, tops, matched
traceVars == <<work, cursor, clock, bases, stacks, tops, matched>>
TraceInit ==
    /\ WorkInit /\ cursor = 0 /\ clock = 0 /\ matched = TRUE
    /\ bases = [p \in Procs |-> 0] /\ stacks = bases /\ tops = bases

\* Label the actual Kernel!Next transition, not the event supplied by C.
Label ==
    CASE phase = "Run" -> CASE ticks' # ticks -> "Tick"
                              [] phase' = "Load" -> "Spawn"
                              [] phase' = "Unlink" -> "ReadStatus"
                              [] OTHER -> "Leave"
      [] phase = "Load" -> IF phase' = "Destroy" THEN "RejectImage" ELSE "Load"
      [] phase = "Thread" -> IF phase' = "Destroy" THEN "NoTCB" ELSE "TCB"
      [] phase = "Stack" -> IF phase' = "Linked" THEN "Linked" ELSE "NoStack"
      [] phase = "Linked" -> "Publish"
      [] phase = "Schedule" -> IF current' = current THEN "Skip" ELSE "Schedule"
      [] OTHER -> phase
Value ==
    CASE Label = "Tick" -> IF current = Boot THEN 0 ELSE 1
      [] Label = "Leave" -> status'[current]
      [] Label = "ReadStatus" -> result'
      [] Label = "Destroy" -> IF result = Nil THEN 1 ELSE result
      [] OTHER -> 0

\* Bind new physical identities only at acquisition. Keep them stable until
\* teardown; do not infer the correct directory from the observed CR3.
Bind(e) ==
    /\ bases' = CASE Label = "Spawn" -> [bases EXCEPT ![target'] = e.dirs[target']]
                  [] Label = "Destroy" -> [bases EXCEPT ![target] = 0]
                  [] OTHER -> bases
    /\ stacks' = CASE Label = "Linked" -> [stacks EXCEPT ![target] = e.stacks[target]]
                   [] Label = "Unlink" -> [stacks EXCEPT ![target] = 0]
                   [] OTHER -> stacks
    /\ tops' = CASE Label = "FirstEntry" -> [tops EXCEPT ![current] = e.esp0]
                 [] Label = "Unlink" -> [tops EXCEPT ![target] = 0]
                 [] OTHER -> tops

Frame(f) == f > 0 /\ f % 4096 = 0
PhysicalOK ==
    /\ Frame(KernelBase)
    /\ \A p \in Procs :
        /\ (dir[p] # Nil) <=> Frame(bases[p])
        /\ (p \in Members) <=> Frame(stacks[p])
        /\ p \in entered => (tops[p] > stacks[p] /\ tops[p] <= stacks[p] + 4096)
    /\ Cardinality(({KernelBase} \cup {bases[p] : p \in Procs} \cup
                     {stacks[p] : p \in Procs}) \ {0}) =
       Cardinality(Allocated) + Len(queue)

Base(id) == IF id = Boot THEN KernelBase ELSE bases'[id]
Expected ==
    [step |-> cursor', command |-> pc, event |-> Label, value |-> Value,
     tick |-> clock', masked |-> 1, current |-> current', cpu |-> cpu',
     cr3 |-> Base(cr3'), active |-> Base(active'),
     esp0 |-> IF esp0' \in Procs THEN tops'[esp0'] ELSE 0,
     queue |-> queue', dirs |-> bases', stacks |-> stacks',
     published |-> [p \in Procs |-> IF p \in published' THEN 1 ELSE 0],
     status |-> [p \in Procs |-> IF p \in published' THEN status'[p] ELSE Nil]]

TraceStep ==
    IF Done THEN UNCHANGED traceVars
    ELSE /\ WorkStep
         /\ cursor' = cursor + 1
         /\ clock' = IF ticks' # ticks THEN clock + 1 ELSE clock
         /\ IF cursor' > Len(Log)
               THEN /\ UNCHANGED <<bases, stacks, tops>>
                    /\ matched' = Print(<<"early EOF", cursor', Label>>, FALSE)
               ELSE LET seen == Log[cursor']
                    IN /\ Bind(seen)
                       /\ matched' = IF seen = Expected THEN TRUE
                                     ELSE Print([expected |-> Expected, observed |-> seen], FALSE)
ReplayOK == matched /\ PhysicalOK /\ (Done => cursor = Len(Log))
=========================================================================
