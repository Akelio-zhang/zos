--------------------------- MODULE WaitTrace ---------------------------
EXTENDS Wait, Json
Log == ndJsonDeserialize("trace.ndjson")
VARIABLE cursor, matched
allVars == <<vars,cursor,matched>>
TraceInit == Init /\ mode = Log[1].mode /\ cursor = 1 /\ matched = TRUE
Mask == (IF 0 \in Blocked THEN 1 ELSE 0) +
        (IF 1 \in Blocked THEN 2 ELSE 0) +
        (IF 2 \in Blocked THEN 4 ELSE 0)
TraceStep ==
    IF cursor = Len(Log) THEN UNCHANGED allVars
    ELSE LET e == Log[cursor+1]
         IN /\ cursor' = cursor + 1
            /\ IF ENABLED Step(e.event,e.v)
                  THEN /\ Step(e.event,e.v)
                       /\ matched' = (e.cpu = cpu' /\ e.blocked = Mask')
                  ELSE /\ UNCHANGED vars /\ matched' = FALSE
ReplayOK == matched /\ (cursor = Len(Log) => Done)
========================================================================
