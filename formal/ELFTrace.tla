---------------------------- MODULE ELFTrace ----------------------------
EXTENDS ELFCases, Json

\* Each independent run starts with a fresh, empty handle. No sorting:
\* duplicate, reordered, missing and trailing events must not pass.
Log == ndJsonDeserialize("trace.ndjson")
ASSUME {Log[i].trial : i \in DOMAIN Log} = Trials
Events == SelectSeq(Log, LAMBDA e : e.trial = trial)
Pool == Events[1].pool
VARIABLES cursor, matched

\* Map model frame i to the i-th lowest physical address released by the
\* driver. This map is fixed BEFORE the first allocation, not inferred from it.
PoolOK ==
    /\ Len(Pool) = Budget
    /\ Events[1].cr3 > 0 /\ Events[1].cr3 % 4096 = 0
    /\ \A i \in DOMAIN Pool :
        /\ Pool[i] > 0 /\ Pool[i] % 4096 = 0
        /\ i > 1 => Pool[i - 1] < Pool[i]

Label ==
    CASE stage = "Idle" -> IF loaded = {} THEN "Begin" ELSE "Release"
      [] stage = "Destroy" -> "Destroy"
      [] OTHER -> IF stage' = "Destroy" THEN "Abort"
                  ELSE IF stage = "Args" THEN "Publish" ELSE stage

Expected ==
    [trial |-> trial, step |-> cursor', event |-> Label, pool |-> Pool,
     free |-> Budget - Cardinality(busy'),
     mask |-> CHOOSE m \in 0..(2^Budget - 1) :
                \A i \in DOMAIN Pool : ((m \div 2^(i - 1)) % 2 = 1) <=> (i \in busy'),
     frame |-> IF busy' \ busy = {} THEN 0 ELSE Pool[CHOOSE i \in busy' \ busy : TRUE],
     dir |-> IF pages'[1] = <<>> THEN 0 ELSE Pool[pages'[1][1]],
     clean |-> 1, masked |-> 1, cr3 |-> Events[1].cr3, active |-> Events[1].cr3]

Matches ==
    LET seen == IF cursor' > Len(Events) THEN "EOF" ELSE Events[cursor']
    IN IF cursor' <= Len(Events) /\ seen = Expected THEN TRUE
       ELSE Print([expected |-> Expected, observed |-> seen], FALSE)

TraceInit == CaseInit /\ cursor = 0 /\ matched = PoolOK
Complete == cursor > 0 /\ stage = "Idle" /\ loaded = {}
TraceStep ==
    IF Complete
    THEN UNCHANGED <<vars, trial, cursor, matched>>
    ELSE /\ CaseStep
         /\ cursor' = cursor + 1
         /\ matched' = Matches

\* The workload fixes one successor per step. Check the observation as an
\* invariant instead of filtering away a bad successor. Keep deadlock checks
\* on; only a fully consumed load/teardown cycle is allowed to stutter.
ReplayOK == matched /\ (Complete => cursor = Len(Events))
=========================================================================
