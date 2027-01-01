------------------------------ MODULE Wait ------------------------------
EXTENDS Naturals, Sequences
CONSTANTS Interruptible, SkipBlocked, KeepFIFO, OnTime
VARIABLES mode, cpu, pc, q, left, status, result
vars == <<mode,cpu,pc,q,left,status,result>>
Idle == 3
Timed == mode \in {"Sleep","Timers"}
Ring == CASE mode \in {"Gate","Timers"} -> 0..2 [] mode = "Join" -> 0..1 [] OTHER -> {0}
Init ==
    /\ mode \in {"Gate","Join","Sleep","Timers"}
    /\ cpu = 0 /\ pc = [i \in 0..2 |-> "Run"]
    /\ q = <<>> /\ left = [i \in 0..2 |-> 4] /\ status = 1 /\ result = 1
Blocked == {i \in Ring : pc[i] = "Blocked"}
Ready == {i \in Ring : pc[i] \notin {"Blocked","Gone"}}
Distance(i) == IF cpu = Idle THEN i ELSE (i+2-cpu) % 3
Candidates == IF SkipBlocked THEN Ready ELSE Ready \cup Blocked
Pick == IF Candidates = {} THEN Idle
        ELSE CHOOSE i \in Candidates : \A j \in Candidates : Distance(i) <= Distance(j)
\* Boot has one target. With IF accidentally set after Check, a tick
\* can schedule the target to completion before registration.
MaySwitch == IF cpu = Idle THEN Ready # {}
             ELSE pc[cpu] \in {"Run","Blocked","Gone"} \/
                  (Interruptible /\ pc[cpu] = "Checked")
Switch(v) ==
    /\ MaySwitch /\ v = Pick /\ cpu' = v
    /\ UNCHANGED <<pc,q,left,status,result>>
SetPC(i,s) == pc' = [pc EXCEPT ![i] = s]
Check ==
    /\ mode = "Join" /\ cpu = 0 /\ pc[0] = "Run" /\ status = 1
    /\ SetPC(0,"Checked") /\ UNCHANGED <<cpu,q,left,status,result>>
Register ==
    /\ cpu \in Ring
    /\ (mode = "Join" /\ cpu = 0 /\ pc[0] = "Checked") \/
       (mode = "Gate" /\ cpu # 0 /\ pc[cpu] = "Run")
    /\ q' = Append(q,cpu) /\ SetPC(cpu,"Linked")
    /\ UNCHANGED <<cpu,left,status,result>>
Sleep(v) ==
    /\ Timed /\ cpu \in Ring /\ pc[cpu] = "Run" /\ left[cpu] = 4
    /\ v = (IF cpu = 0 THEN 3 ELSE 2)
    /\ left' = [left EXCEPT ![cpu] = v] /\ SetPC(cpu,"Linked")
    /\ UNCHANGED <<cpu,q,status,result>>
Block ==
    /\ cpu \in Ring /\ pc[cpu] = "Linked" /\ SetPC(cpu,"Blocked")
    /\ UNCHANGED <<cpu,q,left,status,result>>
Exit(v) ==
    /\ cpu \in Ring \ {0} /\ pc[cpu] = "Run"
    /\ (Timed => left[cpu] = 0)
    /\ IF mode = "Join" THEN v \in {0,142} /\ status' = v
       ELSE v = 0 /\ UNCHANGED status
    /\ SetPC(cpu,IF mode = "Join" /\ q # <<>> THEN "Notify" ELSE "Gone")
    /\ UNCHANGED <<cpu,q,left,result>>
Due == {i \in Blocked : left[i] = 0}
Pulse ==
    /\ Timed /\ Blocked # {}
    /\ IF cpu = Idle THEN Ready = {} ELSE pc[cpu] = "Run"
    /\ left' = [i \in 0..2 |-> IF i \in Blocked THEN left[i]-1 ELSE left[i]]
    /\ UNCHANGED <<cpu,pc,q,status,result>>
Wake(v) ==
    /\ v \in Blocked
    /\ CASE mode = "Join" -> cpu = 1 /\ pc[1] = "Notify" /\ v = 0
         [] mode = "Gate" -> cpu \in Ring /\ pc[cpu] = "Run" /\ (KeepFIFO => v = Head(q))
         [] OTHER -> (OnTime => v \in Due /\ \A j \in Due : v <= j)
    /\ pc' = IF mode = "Join" THEN [pc EXCEPT ![0] = "Run", ![1] = "Gone"]
             ELSE [pc EXCEPT ![v] = "Run"]
    /\ q' = IF Timed THEN q ELSE Tail(q)
    /\ UNCHANGED <<cpu,left,status,result>>
Collect(v) ==
    /\ mode = "Join" /\ cpu = 0 /\ pc[0] = "Run" /\ result = 1
    /\ status # 1 /\ v = status /\ result' = v
    /\ UNCHANGED <<cpu,pc,q,left,status>>
Step(e,v) ==
    /\ UNCHANGED mode
    /\ (Timed /\ Due # {} => e = "Wake")
    /\ CASE e = "Dispatch" -> Switch(v)
         [] e = "Check" -> v = 0 /\ Check
         [] e = "Register" -> v = 0 /\ Register
         [] e = "Block" -> v = 0 /\ Block
         [] e = "Exit" -> Exit(v)
         [] e = "Sleep" -> Sleep(v)
         [] e = "Pulse" -> v = 0 /\ Pulse
         [] e = "Wake" -> Wake(v)
         [] e = "Collect" -> Collect(v)
         [] OTHER -> FALSE
Events == {"Dispatch","Check","Register","Block","Exit","Sleep","Pulse","Wake","Collect"}
Done == CASE mode = "Join" -> result # 1
          [] mode = "Gate" -> pc[1] = "Gone" /\ pc[2] = "Gone" /\ cpu = 0
          [] OTHER -> cpu = 0 /\ pc[0] = "Run" /\ left[0] = 0 /\
                      (\A i \in Ring \ {0} : pc[i] = "Gone")
Next == \E e \in Events, v \in {0,1,2,3,142} : Step(e,v)
NoLostWake == mode = "Join" /\ status # 1 /\ pc[1] = "Gone" => 0 \notin Blocked
QueueOK == ~Timed =>
    /\ {q[i] : i \in DOMAIN q} = Blocked \cup {i \in Ring : pc[i] = "Linked"}
    /\ Len(q) <= 2 /\ (Len(q) = 2 => q[1] # q[2])
TimerOK == \A i \in Ring : left[i] \in 1..3 => pc[i] \in {"Linked","Blocked"}
StatusOK == result # 1 => result = status /\ pc[1] = "Gone"
PickOK == MaySwitch => IF Ready = {} THEN Pick = Idle ELSE Pick \in Ready
DispatchOK == [][(\A v \in 0..3 : Step("Dispatch",v) =>
    IF Ready = {} THEN v = Idle ELSE v \in Ready)]_vars
\* The finite workload ultimately executes each enabled instruction,
\* delivers PIT interrupts and services the gate. No fairness for arbitrary users.
Spec == Init /\ [][Next]_vars /\ (\A e \in Events : SF_vars(\E v \in {0,1,2,3,142} : Step(e,v)))
Progress == (mode = "Join" ~> (result # 1)) /\ (Timed ~> Done)
Service == \A i \in 0..2 : (i \in Ready) ~> (cpu = i)
GateProgress == \A i \in 1..2 : (mode = "Gate" /\ i \in Blocked) ~> (cpu = i)
=============================================================================
