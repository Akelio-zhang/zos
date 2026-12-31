----------------------------- MODULE Memory -----------------------------
EXTENDS Naturals, Sequences, FiniteSets

\* Refine P0's image token. Two reusable private spaces share one PMM.
\* Allocation order: directory, first text frame, user table, [BSS], stack.
CONSTANTS Handles, None, Frames, Reserved
ASSUME /\ None \notin Handles /\ Reserved \subseteq Frames /\ Frames \subseteq Nat
       /\ 0 \in Reserved

VARIABLES busy, residue, pages, loaded, target, stage
vars == <<busy, residue, pages, loaded, target, stage>>
Usable == Frames \ Reserved
Free == Usable \ busy
Refs(p) == {pages[p][i] : i \in DOMAIN pages[p]}
Init ==
    /\ busy = {} /\ residue = Frames
    /\ pages = [p \in Handles |-> <<>>] /\ loaded = {}
    /\ target = None /\ stage = "Idle"

\* The caller can start a load or destroy a previously returned image.
Begin(p) ==
    /\ stage = "Idle" /\ target' = p
    /\ stage' = IF p \in loaded THEN "Destroy" ELSE "Directory"
    /\ loaded' = loaded \ {p}
    /\ UNCHANGED <<busy, residue, pages>>

\* pmm_alloc scans from page 0 and zeroes before returning. residue means
\* possible data from a *previous* owner, not writes by the current one.
Candidates == Free
Clear(f) == residue \ {f}
Allocate(at, after) ==
    /\ stage = at /\ Candidates # {}
    /\ LET f == CHOOSE i \in Candidates : \A j \in Candidates : i <= j
       IN /\ busy' = busy \cup {f} /\ residue' = Clear(f)
          /\ pages' = [pages EXCEPT ![target] = Append(@, f)]
    /\ stage' = after /\ UNCHANGED <<loaded, target>>

\* Any allocation can fail, including when no candidate exists. Invalid
\* arguments can also fail after build_stack has already mapped a page.
\* When the user table allocation fails, the first text frame is NOT in a
\* PTE yet. address_space_map_user must free it locally, before ELF unwind.
UndoPending(f) == busy \ {f}
Abort ==
    /\ stage \notin {"Idle", "Destroy"}
    /\ IF stage = "Table"
          THEN LET f == pages[target][2]
               IN /\ busy' = UndoPending(f) /\ residue' = residue \cup {f}
                  /\ pages' = [pages EXCEPT ![target] = <<@[1]>>]
          ELSE UNCHANGED <<busy, residue, pages>>
    /\ stage' = "Destroy" /\ UNCHANGED <<loaded, target>>

Publish ==
    /\ stage = "Args" /\ loaded' = loaded \cup {target}
    /\ stage' = "Idle" /\ target' = None
    /\ UNCHANGED <<busy, residue, pages>>

\* No directory means the first allocation failed: no frees are needed.
\* Otherwise walk private mappings only, then release table and directory.
Destroy ==
    /\ stage = "Destroy"
    /\ busy' = busy \ Refs(target) /\ residue' = residue \cup Refs(target)
    /\ pages' = [pages EXCEPT ![target] = <<>>]
    /\ stage' = "Idle" /\ target' = None /\ UNCHANGED loaded

Next ==
    \/ \E p \in Handles : Begin(p)
    \/ Allocate("Directory", "Text")
    \/ Allocate("Text", "Table")
    \/ Allocate("Table", "Data") \/ Allocate("Table", "Stack")
    \/ Allocate("Data", "Stack") \/ Allocate("Stack", "Args")
    \/ Abort \/ Publish \/ Destroy
Spec == Init /\ [][Next]_vars /\ WF_vars(Next)

ReservedSafe == busy \subseteq Usable
ZeroOnReuse == busy \intersect residue = {}
\* Compare bitmap with independent per-space references, counting aliases
\* even when the same physical number occurs twice within one image.
FrameAccounting ==
    /\ busy = UNION {Refs(p) : p \in Handles}
    /\ Cardinality(busy) = Cardinality(UNION
           {{<<p, i>> : i \in DOMAIN pages[p]} : p \in Handles})
ImagesOK ==
    /\ (stage = "Idle") <=> (target = None)
    /\ target \notin loaded
    /\ \A p \in Handles :
        /\ p \in loaded => Len(pages[p]) \in {4, 5}
        /\ p \notin loaded /\ p # target => pages[p] = <<>>
PeerPreserved == [][\A p \in loaded : pages'[p] = pages[p]]_vars
LoadTerminates == (stage # "Idle") ~> (stage = "Idle")
=========================================================================
