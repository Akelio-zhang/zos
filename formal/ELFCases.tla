---------------------------- MODULE ELFCases ----------------------------
EXTENDS Memory, TLC

\* <<ELF (0 echo / 1 counter), available frames, null last argument>>.
\* Use the invalid argv only at full capacity so it reaches build_stack.
VARIABLE trial
Trials == ({0, 1} \X (0..5) \X {0}) \cup ({0, 1} \X {5} \X {1})
Budget == trial[2]
Limited == Free \intersect (1..Budget)

CaseInit == Init /\ trial \in Trials

\* Restrict Memory!Next to the two embedded images. There are no injected
\* allocation failures: a request fails iff the real budget is exhausted.
CaseStep ==
    /\ Next
    /\ UNCHANGED trial
    /\ IF stage = "Args" THEN (stage' = "Destroy") = (trial[3] = 1)
       ELSE IF stage \in {"Idle", "Destroy"} THEN TRUE
       ELSE /\ (stage' = "Destroy") = (Limited = {})
            /\ stage = "Table" /\ stage' # "Destroy" =>
                   stage' = (IF trial[1] = 1 THEN "Data" ELSE "Stack")

\* Emit only when the model reaches the actual failure or publication edge.
Generate ==
    /\ CaseStep
    /\ IF stage # "Idle" /\ stage' \in {"Idle", "Destroy"} /\ stage # "Destroy"
          THEN PrintT(<<"ZOS", trial[1], Budget, trial[3], stage, stage'>>)
          ELSE TRUE
=========================================================================
