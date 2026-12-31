--------------------------- MODULE KernelCases ---------------------------
EXTENDS Kernel, TLC

\* Commands for Boot, not a script of expected kernel observations. A Pulse
\* supplies Quantum Boot interrupts. A nonzero argument sets a counter's stop
\* flag before waiting. The other tasks must run until Boot resumes.
Plan ==
    << <<"HeapFail",1>>, <<"StackFail",1>>, <<"BadArgs",2>>,
       <<"Counter",1>>, <<"Counter",2>>, <<"Fault",3>>,
       <<"Pulse",0>>, <<"Pulse",0>>, <<"Reap",3>>,
       <<"Pulse",1>>, <<"Reap",1>>,
       <<"Echo",1>>, <<"Pulse",0>>, <<"Reap",1>>,
       <<"Pulse",2>>, <<"Reap",2>>, <<"Pulse",0>>,
       \* Change ring order and which counter exits first.
       <<"Counter",2>>, <<"Fault",3>>, <<"Counter",1>>,
       <<"Pulse",0>>, <<"Reap",3>>, <<"Pulse",2>>, <<"Reap",2>>,
       <<"Pulse",1>>, <<"Reap",1>> >>

VARIABLES pc, image
work == <<vars, pc, image>>
WorkInit == Init /\ pc = 1 /\ image = [p \in Procs |-> ""]
Done == pc > Len(Plan)
Op == Plan[pc][1]
Arg == Plan[pc][2]
Boundary == phase = "Run" /\ current = Boot /\ ticks = 0

\* Constrain nondeterministic inputs to Kernel!Next. Directory identity is
\* abstract here; replay binds the physical address anew on every spawn.
BootChoice ==
    CASE Op = "Pulse" -> ticks' # ticks
      [] Op = "Reap" -> phase' = "Unlink" /\ target' = Arg
      [] OTHER -> phase' = "Load" /\ target' = Arg /\ dir'[Arg] = Arg
UserChoice ==
    IF image[current] = "Counter" /\ current # Arg
    THEN ticks' # ticks
    ELSE status'[current] = (IF image[current] = "Fault" THEN 142 ELSE 0)
WorkStep ==
    /\ ~Done
    /\ Next
    /\ CASE phase = "Run" -> IF current = Boot THEN BootChoice ELSE UserChoice
         [] phase = "Load" -> (phase' = "Destroy") = (Op = "BadArgs")
         [] phase = "Thread" -> (phase' = "Destroy") = (Op = "HeapFail")
         [] phase = "Stack" -> (phase' = "Destroy") = (Op = "StackFail")
         [] OTHER -> TRUE
    /\ image' = IF phase = "Linked" THEN [image EXCEPT ![target] = Op] ELSE image
    /\ pc' = IF Boundary' THEN pc + 1 ELSE pc

CleanFinish == Done => (Boundary /\ published = {} /\ queue = <<Boot>> /\ Allocated = {})
Generate ==
    IF Done THEN UNCHANGED work
    ELSE /\ WorkStep
         /\ IF Boundary THEN PrintT(<<"BOOT", pc, Op, Arg, Quantum>>) ELSE TRUE
=========================================================================
